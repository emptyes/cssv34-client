#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test_asset_bounds"; rmdir "$tmp"' EXIT
python3 -B devtools/test_bsp.py -v
"${CXX:-g++}" -std=c++17 -O2 -DNDEBUG -DPOSIX=1 -D_POSIX=1 -DLINUX=1 -D_LINUX=1 \
    -DPLATFORM_POSIX=1 -DGNUC -DCOMPILER_GCC=1 -DPLATFORM_64BITS=1 \
    -Ipublic -Ipublic/tier0 -Ipublic/tier1 -Ipublic/mathlib -Icommon \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    devtools/test_asset_bounds.cpp bitmap/imageformat.cpp -o "$tmp/test_asset_bounds"
"$tmp/test_asset_bounds"
