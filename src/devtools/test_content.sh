#!/bin/sh
# Linux release build. Fixtures stay outside the source tree and are never published.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/dm_lockdown.bsp" "$tmp/new_tf2_logo.vtf" "$tmp/binary_v2.dmx"; rmdir "$tmp"' EXIT

fetch() {
    curl --fail --silent --show-error --retry 3 --max-time 90 \
        "https://raw.githubusercontent.com/$1" -o "$tmp/$2"
    printf '%s  %s\n' "$3" "$tmp/$2" | sha256sum --check
}

sdk=ValveSoftware/source-sdk-2013/80092f45d567dd680e798f1f9245e719f5fe2155/game
tools=TeamSpen210/srctools/2f15a30c9ffeebe75e4887735354d70a97c43e93/tests
fetch "$sdk/mod_hl2mp/maps/dm_lockdown.bsp" dm_lockdown.bsp \
    93e4c7367b99cf35bae30467acc10c31c8bea48ac5199e80f5e73cc490da3523
fetch "$sdk/mod_tf/materials/logo/new_tf2_logo.vtf" new_tf2_logo.vtf \
    e99cc59681372c08a8210453c0c4b9ea9bad96e2c9e887b8132b2ff2acc99d4c
fetch "$tools/test_dmx/binary_v2.dmx" binary_v2.dmx \
    e9537ed25c1694ae0036751dbc9920a7fee00bb85a46a9e4b4f1653169146c86

sh devtools/check_content.sh --test-legacy-cube

# Check decoded properties as well as success codes.
map=$(python3 devtools/check_bsp.py -v "$tmp/dm_lockdown.bsp") || { echo "$map"; exit 1; }
printf '%s\n' "$map"
printf '%s\n' "$map" | grep -q 'dm_lockdown.bsp: OK$'
printf '%s\n' "$map" | grep -q 'faces 6536, leafs 2725, nodes 2682'
assets=$(sh devtools/check_content.sh "$tmp/new_tf2_logo.vtf" "$tmp/binary_v2.dmx") || { echo "$assets"; exit 1; }
printf '%s\n' "$assets"
printf '%s\n' "$assets" | grep -q 'new_tf2_logo.vtf: 2048x512, 1 frames, 12 mips'
printf '%s\n' "$assets" | grep -q 'binary_v2.dmx: DmeRootElement, 4 attributes'
