#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test_client_handshake"; rmdir "$tmp"' EXIT
"${CXX:-g++}" -std=c++17 -O2 -DNDEBUG -DPOSIX=1 -D_POSIX=1 -DLINUX=1 -D_LINUX=1 \
    -DPLATFORM_POSIX=1 -DGNUC -DCOMPILER_GCC=1 -DPLATFORM_64BITS=1 \
    -Ipublic -Ipublic/tier0 -Ipublic/tier1 -Ipublic/mathlib -Icommon \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    devtools/test_client_handshake.cpp tier1/NetAdr.cpp -o "$tmp/test_client_handshake"
"$tmp/test_client_handshake"
