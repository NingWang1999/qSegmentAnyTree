"""Test the installed model with synthetic coordinates, without any user data."""
import numpy as np
import torch
import worker

if not torch.cuda.is_available():
    raise RuntimeError("No CUDA device in Ubuntu.")
major, minor = torch.cuda.get_device_capability()
if major != 8 and (major, minor) != (9, 0):
    raise RuntimeError(f"GPU architecture sm_{major}{minor} is outside the tested CUDA build family.")
import pointops
import torch_cluster
import torch_scatter
import spconv
import flash_attn

xyz = np.random.default_rng(7).uniform([-3, -3, 0], [3, 3, 10], (4096, 3)).astype(np.float32)
grid = xyz, np.ones(len(xyz), dtype=np.int64), np.arange(len(xyz))
ids, sem, scores = worker.predict(grid, 300000, True)
if len(ids) != len(xyz) or sem.max() > 2 or len(scores) != ids.max() + 1:
    raise RuntimeError("Unexpected prediction format.")
print("PASS: GPU model, fusion and point labels.")
