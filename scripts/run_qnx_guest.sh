#!/bin/sh
# Copy the qcc build into a running QNX guest, run both modes under load,
# capture pidin while each runs, copy everything back and plot it.
#
# Env: SSH_PORT (2222), SSH_KEY (key given to mkqnximage --ssh-ident),
#      DURATION (60), LOAD (2 = guest vCPUs), LABEL.
set -eu
cd "$(dirname "$0")/.."
PORT="${SSH_PORT:-2222}"
KEY="${SSH_KEY:?set SSH_KEY to the private key matching --ssh-ident}"
DUR="${DURATION:-60}"
LOAD="${LOAD:-2}"
OUT="${OUT:-results/qnx}"
LABEL="${LABEL:-QNX 8.0 in QEMU, x86_64}"
O="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR"
SSH="ssh $O -p $PORT root@127.0.0.1"
SCP="scp -q -O $O -P $PORT"

file blurtrigger | grep -q ldqnx || { echo "blurtrigger is not a QNX binary; run 'make qnx'"; exit 1; }
$SCP blurtrigger root@127.0.0.1:/data/home/root/blurtrigger
$SSH "cd /data/home/root && rm -rf qnx && mkdir qnx && {
  echo \"uname: \$(uname -a)\"; pidin info | head -4
  echo load_threads: $LOAD; echo duration_s: $DUR per mode; } > qnx/environment.txt
for m in rt naive; do
  ./blurtrigger --mode \$m --duration $DUR --load $LOAD --churn --seed 1 --out qnx/\$m.csv 2> qnx/\$m.log &
  sleep $(( DUR / 3 + 1 ))
  { echo \"# pidin -p blurtrigger -F '%a %b %h %p %J %B' during --mode \$m\"
    pidin -p blurtrigger -F '%a %b %h %p %J %B'; } > qnx/pidin_\$m.txt
  wait
done"
mkdir -p "$OUT"
$SCP 'root@127.0.0.1:/data/home/root/qnx/*' "$OUT/"
python3 scripts/plot_jitter.py --rt "$OUT/rt.csv" --naive "$OUT/naive.csv" \
    --out-dir "$OUT" --label "$LABEL" \
    --platform-note "QNX 8.0 guest under QEMU. Emulation inflates absolute latencies."
cat "$OUT"/pidin_rt.txt "$OUT"/rt.log "$OUT"/naive.log
