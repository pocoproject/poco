#!/bin/bash
# Runs benchmark programs alternately, with the order rotated by one per round.
#
#   rounds.sh <rounds> <outdir> <program>...
#       Each run writes <outdir>/<name>.<round>.txt; <name> is the file name of the
#       program without the prefix "bench-".
#       BENCH_ARGS is passed to every program, for example "--min-time-ms 40 --samples 5 dec_".
#       BENCH_CPU pins every run to that CPU with taskset.
#
#   table.py <outdir> <name>... then prints the best time per scenario and the ratios
#   against the first name.
set -euo pipefail

if [ $# -lt 3 ]; then
	echo "usage: $0 <rounds> <outdir> <program>..." >&2
	exit 2
fi

rounds=$1
out=$2
shift 2
programs=("$@")
count=${#programs[@]}
read -r -a args <<< "${BENCH_ARGS:-}"
pin=()
if [ -n "${BENCH_CPU:-}" ]; then
	pin=(taskset -c "$BENCH_CPU")
fi

mkdir -p "$out"
uptime
for ((r = 0; r < rounds; ++r)); do
	for ((k = 0; k < count; ++k)); do
		program=${programs[$(((r + k) % count))]}
		name=$(basename "$program")
		name=${name#bench-}
		"${pin[@]}" "$program" "${args[@]}" > "$out/$name.$r.txt"
	done
done
uptime
