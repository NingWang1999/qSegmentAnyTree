# Build v1.0.0

The release targets x64 Windows and an x86-64 WSL2 Ubuntu distribution. Run Windows commands from the repository root. No GitHub credentials, personal directories, study data, host binaries or model files are required in the source repository.

## Native plugin

Use PowerShell 7 with MSVC x64, the Windows SDK and Qt development tools. Match the source snapshot, CC DLLs, compiler runtime and Qt version. This plugin uses the CloudCompare headers directly and generates MSVC import libraries from the host DLL export tables. Use separate output trees for different SDKs.

| Target | Source archives, extracted with original folder names | Host and Qt |
|---|---|---|
| stable | [CloudCompare v2.14.0](https://codeload.github.com/CloudCompare/CloudCompare/zip/refs/tags/v2.14.0), [CCCoreLib](https://codeload.github.com/CloudCompare/CCCoreLib/zip/38bd1542efa51db7e1afd93c61102a86210e2f1c) | [Official portable archive](https://www.cloudcompare.org/release/CloudCompare_v2.14.0_bin_x64.7z), Qt 6.8.3 MSVC 2022 x64 |
| alpha | [CloudCompare snapshot](https://codeload.github.com/CloudCompare/CloudCompare/zip/1871d4e6021a19f0f268fa67067d8251365feab8), [CCCoreLib](https://codeload.github.com/CloudCompare/CCCoreLib/zip/eb779a3c78145e090e9957b6c6f4001601900a2d) | CloudCompare 2.14.alpha September 13 2025, Qt 5.15.2 x64 |

Qt should provide bin/moc.exe, bin/rcc.exe and include/QtCore or include/qt/QtCore. Qt 6.8.3 qtbase is sufficient. Replace the example roots with the actual SDK paths. Pass -VisualStudio with the installation root if vswhere cannot locate the C++ tools.

```powershell
.\scripts\build.ps1 -Target stable -CloudCompare D:\CC214 -Sdk D:\sdk214 -Qt D:\Qt683
.\scripts\build.ps1 -Target alpha -CloudCompare D:\CCalpha -Sdk D:\sdkAlpha -Qt D:\Qt5152
.\scripts\build.ps1 -Target stable -CloudCompare D:\CC214 -Sdk D:\sdk214 -Qt D:\Qt683 -TestNative
python -B test_worker.py -v
```

Run build/stable/test_native.exe with the host directory first in PATH and QT_QPA_PLATFORM_PLUGIN_PATH set to its platforms directory. Repeat for alpha. Without arguments the test covers clipping, colour separation, malformed replies, ID 0, global shift, scale and splitting existing labels. With a little-endian float32 XYZ stream and a zero-based point index it runs an 8 m crop through the installed model. The optional stress argument in place of the index repeats input coordinates to exercise 200 million lookups. This does not allocate a 200-million-point CloudCompare object.

## Linux pointops wheel

Build with a separate Python 3.10 environment containing torch 2.5.1+cu121, ninja, setuptools 80.10.2, pip and wheel. Use the full CUDA 12.1 development headers, nvcc and a supported C++ compiler. With component-only toolkits, include the appropriate nvidia/*/include folders in CPATH. Download the pinned [upstream source](https://codeload.github.com/SmartForest-no/SegmentAnyTreeV2/zip/40f82a84b61d8b921ef19eecc0dbeec4bb49daa2) and extract it. Use an empty working directory.

```bash
export CUDA_HOME=/usr/local/cuda-12.1
bash /path/to/qSegmentAnyTree/scripts/build-pointops.sh /path/to/SegmentAnyTreeV2-40f82a84b61d8b921ef19eecc0dbeec4bb49daa2
```

The compiled extension targets sm_80, sm_86, sm_89 and sm_90 with PTX for 9.0. Only sm_89 was tested on physical hardware. The installer uses a separate versioned environment and exact dependency lists. Its GPU probe runs real weights with synthetic input.

## Create and check a release

```powershell
python -B scripts/package.py --wheel D:\wheels\pointops-1.0-cp310-cp310-linux_x86_64.whl
```

Use a fresh --out path if the archive already exists. The script builds an allowlisted ZIP and SHA-256 sidecar. Extract the ZIP and run Install.cmd, Check.cmd, then Start.cmd. Also verify Review.cmd on a labelled cloud. A tagged release includes both DLLs and the wheel. Ordinary source ZIPs intentionally omit binaries.

The launcher sets CC_PLUGIN_PATH only in the child process. For command line testing, point it at the extracted bin/stable or bin/alpha directory and run the matching CloudCompare.exe with `-SILENT -AUTO_SAVE OFF -O sample.bin -SATV2 -SATV2_SPLIT -SELECT_ENTITIES -NOT -FIRST 1 -C_EXPORT_FMT BIN -SAVE_CLOUDS ALL_AT_ONCE FILE parts.bin`. Use a new output filename. For pre-labelled data omit -SATV2. The CLI expects metres and one input cloud. The GUI accepts metre, centimetre or millimetre units.

When changing the release version, update the host path in Plugin.cpp, the WSL environment in installer/setup.py, the kit name and documentation together. The alpha and stable builds must always use separate plugin directories.
