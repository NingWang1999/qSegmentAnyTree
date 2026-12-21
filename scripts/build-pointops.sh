#!/usr/bin/env bash
# Run from an empty output directory with the pinned Python/Torch and CUDA 12.1.
set -euo pipefail
upstream="$(realpath "$1")"
out="$PWD"
: "${CUDA_HOME:?Set CUDA_HOME to the CUDA 12.1 toolkit}"
export PATH="$CUDA_HOME/bin:$PATH"
export MAX_JOBS="${MAX_JOBS:-2}"
export TORCH_CUDA_ARCH_LIST='8.0;8.6;8.9;9.0+PTX'
export CFLAGS="-ffile-prefix-map=$HOME=/opt -fmacro-prefix-map=$HOME=/opt"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="-Wl,-s"
python -c 'import sys,torch; assert sys.version_info[:2]==(3,10) and torch.__version__=="2.5.1+cu121"'
work="$(mktemp -d /tmp/qsat-pointops-XXXXXXXX)"
cd "$work"
cp -r "$upstream"/libs/pointops/{src,functions,LICENSE_Pointcept,setup.py,__init__.py} .
python -m pip wheel --no-deps --no-build-isolation . -w "$out"
