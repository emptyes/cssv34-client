#!/bin/sh
# Builds the model fuzzers (libFuzzer, AddressSanitizer, UndefinedBehaviorSanitizer)
# and runs each of them for a while.
#
#   devtools/fuzz/run.sh [seconds per fuzzer] [work directory]
#
# Run from src/. Needs clang with the compiler-rt libraries (Debian/Ubuntu: clang and
# libclang-rt-dev). A crash leaves its input in <work>/crash-<target>-*; the script exits
# with an error then. Corpora stay in <work>/corpus_* for the next run.
set -eu

SECONDS_EACH=${1:-60}
WORK=${2:-build_fuzz}
CXX=${CXX:-clang++}

FLAGS="-std=c++17 -O1 -g -fno-omit-frame-pointer -w
	-DPOSIX=1 -D_POSIX=1 -DLINUX=1 -D_LINUX=1 -DPLATFORM_POSIX=1 -DGNUC -DCOMPILER_GCC=1 -DPLATFORM_64BITS=1 -DNDEBUG
	-Ipublic -Ipublic/tier0 -Ipublic/tier1 -Ipublic/mathlib -Icommon -Idatacache -Idevtools/fuzz"
# the model structures are packed; unaligned reads of them are what the engine does too
SAN="-fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all"

mkdir -p "$WORK/seeds"
$CXX $FLAGS $SAN devtools/fuzz/check_builder.cpp -o "$WORK/check_builder"
"$WORK/check_builder" "$WORK/seeds"

status=0
for t in mdl vvd vtx; do
	T=$(echo $t | tr a-z A-Z)
	$CXX $FLAGS $SAN -fsanitize=fuzzer -DFUZZ_$T devtools/fuzz/fuzz_model.cpp -o "$WORK/fuzz_$t"
	mkdir -p "$WORK/corpus_$t"
	cp "$WORK/seeds/seed.$t" "$WORK/corpus_$t/"
	echo "=== fuzz_$t: $SECONDS_EACH s"
	if ! "$WORK/fuzz_$t" -max_total_time="$SECONDS_EACH" -timeout=10 -rss_limit_mb=2048 -max_len=262144 \
		-artifact_prefix="$WORK/crash-$t-" -print_final_stats=1 "$WORK/corpus_$t" > "$WORK/fuzz_$t.log" 2>&1; then
		echo "fuzz_$t FAILED:"; tail -60 "$WORK/fuzz_$t.log"; status=1
	else
		grep -E "stat::number_of_executed_units|cov:" "$WORK/fuzz_$t.log" | tail -2
	fi
done
exit $status
