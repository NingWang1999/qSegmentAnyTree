# Component notices

The qSegmentAnyTree CloudCompare plugin is distributed under GNU GPL version 2 only. See [LICENSE](LICENSE). No warranty is provided. The release contains the plugin sources under source/ and build instructions under source/docs/BUILD.md. The GitHub repository contains the same sources at the release tag.

| Component | Provenance and distribution |
|---|---|
| CloudCompare | [2.14.0](https://github.com/CloudCompare/CloudCompare/tree/v2.14.0) and [September 2025 snapshot](https://github.com/CloudCompare/CloudCompare/tree/1871d4e6021a19f0f268fa67067d8251365feab8). The plugin links the corresponding ccDefaultPluginInterface.cpp. Unmodified stub source and header are provided for each host under third_party. The source files retain their copyright notices and GPL v2 terms. Also see [the project notice](licenses/CloudCompare.txt). |
| CCCoreLib | SDK dependencies [stable](https://github.com/CloudCompare/CCCoreLib/tree/38bd1542efa51db7e1afd93c61102a86210e2f1c) and [alpha](https://github.com/CloudCompare/CCCoreLib/tree/eb779a3c78145e090e9957b6c6f4001601900a2d). See the corresponding repositories for the library notices. |
| SegmentAnyTreeV2 | [SmartForest-no release commit](https://github.com/SmartForest-no/SegmentAnyTreeV2/tree/40f82a84b61d8b921ef19eecc0dbeec4bb49daa2), Copyright 2026 NIBIO. See [MIT license](licenses/SegmentAnyTreeV2.txt). The inference source and weights are downloaded from upstream on installation. |
| Pointcept pointops | Built from [libs/pointops](https://github.com/SmartForest-no/SegmentAnyTreeV2/tree/40f82a84b61d8b921ef19eecc0dbeec4bb49daa2/libs/pointops). Copyright 2023 Pointcept. [MIT license](licenses/Pointcept.txt) is included with the binary extension. |
| Qt, PyTorch, NVIDIA libraries, Flash Attention, PyG, uv and other packages | Installed or loaded separately under their respective upstream terms. Versions, download locations and checks are documented in installer/. The CloudCompare application, Qt, CUDA toolkit, model weights and Python runtime are not embedded in the release ZIP. |

For research cite Wielgosz, Puliti and Astrup, [SegmentAnyTreeV2](https://arxiv.org/abs/2606.08206). The [Treeiso sample](https://github.com/iLJaXn/treeiso/tree/main/data) used for validation is not distributed.
