#!/bin/bash
# Usage: run_round.sh <round> <rotation> [options prefix, e.g. "engine.backend=asmjit;"]: runs the five configurations at the same time, each on its own three cores of node 0
set -u
round=$1; rotation=$2; extra=${3:-}
B=/data-ssd/lukas/nes-naut04-steer/cmake-build-release-libstdcxx-none
R=/data-ssd/lukas/nes-naut04-steer-results
OFF="tracing.checkOperands=false;tracing.checkDivergence=false"
names=(pause follow follow-cycles follow-operations checks)
opts=("$OFF" "$OFF;tracing.followAfterMerge=always" "$OFF;tracing.followAfterMerge=always;tracing.followSteering=cycles"
      "$OFF;tracing.followAfterMerge=always;tracing.followSteering=operations" "")
pids=()
for i in 0 1 2 3 4; do
  slot=$(( (i + rotation) % 5 )); cores="$((slot*3))-$((slot*3+2))"
  name=${names[$i]}; out=$R/r$round-$name
  rm -rf $out.jsonl $out-wd
  ( cd /data-ssd/lukas/nes-naut04-steer && NES_NAUTILUS_OPTIONS="${extra}${opts[$i]}" NES_NAUTILUS_STATS_FILE=$out.jsonl \
    numactl --membind=0 taskset -c $cores $B/nes-systests/systest/systest -t nes-systests/operator -n 2 \
    --disableConfigFile $R/disable.yaml --workingDir $out-wd -- --worker.default_query_execution.execution_mode=COMPILER \
    > $out.log 2>&1; echo "exit $?" >> $out.log ) &
  pids+=($!)
  echo "$name cores $cores" >> $R/r$round-placement.txt
done
wait "${pids[@]}"
