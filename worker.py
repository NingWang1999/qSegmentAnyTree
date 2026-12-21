"""WSL worker for the qSegmentAnyTree CloudCompare plugin. One request per process."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import os
from pathlib import Path
import struct
import sys
import threading
import time

ROOT = Path(__file__).resolve().parent
WEIGHTS = ROOT / "model.pth"
SHA256 = "045e1ee817257f04592ee6857da6d1860ff9bb5e640b8b8f91c3184f2b1e7fb0"
RECORD = [("key", "<u8"), ("xyz", "<f4", (3,)), ("count", "<u4")]


def verify_weights():
    digest = hashlib.sha256()
    with WEIGHTS.open("rb") as f:
        for block in iter(lambda: f.read(8 << 20), b""):
            digest.update(block)
    if digest.hexdigest() != SHA256:
        raise ValueError("Wrong FOR-instance v3 checkpoint. Check model.pth and Git LFS.")


def read_grid(stream, count, points):
    import numpy as np
    if not 0 < count <= points <= 0xffffffff:
        raise ValueError("Invalid grid size")
    records = np.empty(count, dtype=RECORD)
    if stream.readinto(records) != records.nbytes:
        raise ValueError("Incomplete voxel records")
    if (not np.isfinite(records["xyz"]).all() or not records["count"].all()
            or int(records["count"].sum(dtype=np.uint64)) != points):
        raise ValueError("Invalid voxel values or point count")
    order = np.argsort(records["key"])
    if np.any(np.diff(records["key"][order]) == 0):
        raise ValueError("Duplicate voxel")
    return records["xyz"][order], records["count"][order].astype(np.int64), order


def window_stats(xyz, step, radius, cap):
    from scipy.spatial import cKDTree
    from segmentanytreev2.voxel import window_centers
    xy = xyz[:, :2]
    sizes = cKDTree(xy).query_ball_point(window_centers(xy, step), r=radius, return_length=True)
    return int(sizes.max()), int((sizes >= 50).sum()), int((sizes > cap).sum())


def restore_labels(labels, semantic, rank, order):
    # Same consecutive-ID convention as predict.segment_points. Undo the sort
    # so that the C++ side can index predictions by voxel insertion order.
    import numpy as np
    ids = np.unique(labels[labels > 0])
    lut = np.zeros(max(0, int(labels.max())) + 1, np.int32)
    lut[ids] = np.arange(1, len(ids) + 1)
    instance = np.empty(len(labels), dtype=np.int32)
    classes = np.empty(len(labels), dtype=np.uint8)
    instance[order] = lut[np.maximum(labels, 0)]
    classes[order] = semantic
    return instance, classes, np.r_[0.0, rank[ids]] if ids.size else np.zeros(1)


def predict(grid, cap, use_flash):
    import numpy as np
    import torch
    sys.path.insert(0, str(ROOT / "upstream"))
    from segmentanytreev2.predict import DEFAULT_CONFIG
    from segmentanytreev2.pipeline import InferenceSettings, window_candidates, semantic_from_votes, fuse
    from segmentanytreev2.voxel import VoxelScene
    from segmentanytreev2.model import load_model

    if not torch.cuda.is_available():
        raise RuntimeError("CUDA unavailable in WSL. Check nvidia-smi.")
    xyz, counts, order = grid
    settings = InferenceSettings(max_voxels=cap)
    if settings.grid != 0.1:
        raise RuntimeError("Plugin requires the 0.1 m model grid")
    peak, total, clipped = window_stats(xyz, settings.step, settings.radius, cap)
    report = f"窗口 {total} 个，最大 {peak:,} 体素，超过 {cap:,} 并抽样 {clipped} 个"
    print("WINDOWS " + report, flush=True)
    if not total:
        raise ValueError("没有达到 50 个体素的推理窗口，请检查单位和选区。")
    verify_weights()
    use_flash = use_flash and importlib.util.find_spec("flash_attn") is not None
    print(f"{torch.cuda.get_device_name(0)} | Flash Attention = {use_flash}", flush=True)
    model, _ = load_model(str(DEFAULT_CONFIG), str(WEIGHTS), flash=use_flash)
    # Only coord and counts are consumed by the pinned pipeline. The inverse
    # map is implicit in the host's key lookup, avoiding a full-size Linux copy.
    scene = VoxelScene(xyz, np.empty(0, np.int64), counts, np.empty((0, 3), np.int32),
                       settings.grid, np.zeros(3, np.float32))
    print("正在分割 …", flush=True)
    candidates, votes, n_windows = window_candidates(model, scene, settings)
    if n_windows != total:
        raise ValueError("Window statistics mismatch")
    uncovered = int((votes.sum(1) == 0).sum())
    classes = semantic_from_votes(votes)
    labels, rank = fuse(candidates, scene, classes, settings)
    peak_gb = torch.cuda.max_memory_allocated() / 2**30
    print(f"STATS {report}，未获投票 {uncovered:,} 体素，PyTorch 显存峰值 {peak_gb:.2f} GiB", flush=True)
    return restore_labels(labels, classes, rank, order)


def write_labels(out, count, instance, semantic, score):
    import numpy as np

    if (instance.shape != (count,) or semantic.shape != (count,) or
            not np.issubdtype(instance.dtype, np.integer) or not np.issubdtype(semantic.dtype, np.integer)
            or instance.min() < 0 or instance.max() > min(count, 16777215)
            or semantic.min() < 0 or semantic.max() > 2
            or score.shape != (int(instance.max()) + 1,) or not np.isfinite(score).all()):
        raise ValueError("Unexpected model output")
    out.write(struct.pack("<4sII", b"SAT2", count, len(score) - 1))
    for data, dtype in ((instance, "<u4"), (semantic, "u1"), (score, "<f4")):
        out.write(np.ascontiguousarray(data, dtype=dtype))
    out.flush()


def watch_cancel():
    # The client holds stdin open during inference. A byte or EOF cancels it.
    os.read(0, 1)
    os._exit(130)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("count", type=int)
    parser.add_argument("points", type=int)
    parser.add_argument("max_voxels", type=int, metavar="CAP")
    parser.add_argument("--no-flash", action="store_true")
    parser.add_argument("--watch", action="store_true")
    args = parser.parse_args()
    if not 10000 <= args.max_voxels <= 1200000:
        parser.error("CAP must be in [10000, 1200000]")
    with os.fdopen(os.dup(1), "wb") as out:
        # Keep native libraries' stdout messages away from the binary result.
        os.dup2(2, 1)
        start = time.monotonic()
        grid = read_grid(sys.stdin.buffer, args.count, args.points)
        if args.watch:
            threading.Thread(target=watch_cancel, daemon=True).start()
        print(f"{args.points:,} 点，{args.count:,} 个非空体素。", flush=True)
        result = predict(grid, args.max_voxels, not args.no_flash)
        write_labels(out, args.count, *result)
        print(f"Finished in {time.monotonic()-start:.1f} s", flush=True)


if __name__ == "__main__":
    main()
