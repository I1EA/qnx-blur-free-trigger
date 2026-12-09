#!/bin/sh
# Boot a stock `mkqnximage --type=qemu --arch=x86_64` image headless with
# QEMU user-mode networking, so no bridge, libvirt or root network setup is
# needed. Guest sshd is forwarded to 127.0.0.1:${SSH_PORT:-2222}.
#
# Usage: scripts/qemu_user_net.sh <image-dir>     (the dir you ran mkqnximage in)
# Uses KVM when /dev/kvm is writable, otherwise TCG (software emulation).
set -eu
IMG="${1:?usage: $0 <mkqnximage-dir>}"
PORT="${SSH_PORT:-2222}"
cd "$IMG"
MAC=$(sed -n "s/^OPT_MACADDR='\(.*\)'/\1/p" output/options 2>/dev/null || true)
[ -n "$MAC" ] || MAC=52:54:00:12:34:56
if [ -w /dev/kvm ]; then ACCEL="-enable-kvm -cpu host"; else ACCEL="-cpu max"; fi
echo "accel: $( [ -w /dev/kvm ] && echo KVM || echo TCG )"
qemu-system-x86_64 -smp "${CPUS:-2}" $ACCEL -m "${RAM:-1G}" \
    -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
    -netdev user,id=net0,hostfwd=tcp:127.0.0.1:${PORT}-:22 \
    -device virtio-net-pci,netdev=net0,mac="$MAC" \
    -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
    -kernel output/ifs.bin -display none -serial file:output/qemu.out \
    -pidfile output/qemu.pid -daemonize
echo "booting; console log: $IMG/output/qemu.out; stop with: kill \$(cat $IMG/output/qemu.pid)"
