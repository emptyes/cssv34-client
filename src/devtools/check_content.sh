#!/bin/sh
set -eu
src=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
(
    cd "$src"
    g++ -std=c++17 -O2 -DNDEBUG -DPOSIX=1 -D_POSIX=1 -DLINUX=1 -D_LINUX=1 -DPLATFORM_POSIX=1 \
        -DGNUC -DCOMPILER_GCC=1 -DPLATFORM_64BITS=1 -D_GLIBCXX_USE_CXX11_ABI=0 \
        -Ipublic -Ipublic/tier0 -Ipublic/tier1 -Ipublic/mathlib -Icommon \
        devtools/check_content.cpp -o build/check_content -Wl,--start-group \
        build/vtf/libvtf.a build/dmxloader/libdmxloader.a build/bitmap/libbitmap.a \
        build/tier2/libtier2.a build/tier1/libtier1.a build/mathlib/libmathlib.a \
        -Wl,--end-group -Lbuild/tier0 -Lbuild/vstdlib -lvstdlib -ltier0 -ldl -lpthread -lz
)
LD_LIBRARY_PATH="$src/build/tier0:$src/build/vstdlib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    exec "$src/build/check_content" "$@"
