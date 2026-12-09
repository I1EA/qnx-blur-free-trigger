#!/bin/sh
# Run the realtime path and the usleep baseline for 60 s each and plot them.
# Numbers from this script on Linux are posix results, not QNX results.
set -eu

cd "$(dirname "$0")/.."

make posix
mkdir -p results

LOAD="$(nproc 2>/dev/null || echo 2)"

{
    echo "uname: $(uname -srvm)"
    echo "nproc: $LOAD"
    echo "compiler: $(gcc -dumpversion)"
    if chrt -f 63 true >/dev/null 2>&1; then
        echo "chrt_sched_fifo_63: permitted"
    else
        echo "chrt_sched_fifo_63: not_permitted"
    fi
} | tee results/environment.txt

echo "---- SCHED_FIFO probe ----"
cat results/environment.txt

echo "---- rt ----"
./blurtrigger --mode rt --duration 60 --load "$LOAD" --churn --seed 1 \
    --out results/rt.csv 2>results/rt.log

echo "---- naive ----"
./blurtrigger --mode naive --duration 60 --load "$LOAD" --churn --seed 1 \
    --out results/naive.csv 2>results/naive.log

python3 scripts/plot_jitter.py \
    --rt results/rt.csv \
    --naive results/naive.csv \
    --out-dir results \
    --label "Linux posix (not QNX)"

echo "---- logs ----"
cat results/rt.log
cat results/naive.log
echo "---- summary ----"
cat results/summary.txt
