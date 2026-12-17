#!/bin/sh
# Offline client checks. No game installation, network connection or display.
set -eu
cd "$(dirname "$0")/.."

sh devtools/test_client_handshake.sh
sh devtools/test_bitbuf.sh
sh devtools/test_assets.sh

tmp=$(mktemp -d)
trap 'rm -f "$tmp/test_ivp_diff_hash" "$tmp/test_timedemo_stats"; rmdir "$tmp"' EXIT
"${CXX:-g++}" -std=c++17 -O2 -DNDEBUG devtools/test_ivp_diff_hash.cpp -o "$tmp/test_ivp_diff_hash"
"$tmp/test_ivp_diff_hash"

"${CXX:-g++}" -std=c++17 -O2 -DNDEBUG devtools/test_timedemo_stats.cpp -o "$tmp/test_timedemo_stats"
"$tmp/test_timedemo_stats"
