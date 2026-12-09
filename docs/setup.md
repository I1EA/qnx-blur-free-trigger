# QNX 8.0 setup and QEMU run

This is the path from a free non-commercial QNX account to running `blurtrigger` in a QNX 8.0 x86_64 guest under QEMU. The posix build (`make posix`) does not need any of it.

**Verified on 9 December 2026** on a Debian 13 x86_64 host with no `/dev/kvm`: QNX Software Center 2.0.4, SDP 8.0 (gcc 12.2.0 `qcc` targets), `mkqnximage`, QEMU 10.0.13 with TCG, and the guest runs whose numbers are in the root README. Every command in sections 4 to 10 is the one that ran. Sections 1 to 3 go through the myQNX website and the Software Center GUI, and the button labels there change over time.

## 1. Account and non-commercial license

1. Create a myQNX account at <https://myqnx.com>.
2. On the QNX Everywhere page, <https://www.qnx.com/products/everywhere/>, request the free non-commercial license. It is attached to the myQNX account and arrives by email with a serial number.
3. Check that the license shows on the account before installing.

## 2. QNX Software Center on Linux

1. From the myQNX downloads area, download QNX Software Center for Linux (`qnx-setup-<version>-linux.run`).
2. Install it:

```bash
chmod +x qnx-setup-*-linux.run
./qnx-setup-*-linux.run
```

3. Sign in with the myQNX account when the Software Center asks. Check the email address carefully. A typo there gives the same "invalid login" error as a wrong password.

## 3. Install SDP 8.0

1. In QNX Software Center, choose **Add Installation**.
2. Select **QNX Software Development Platform 8.0** and keep the default directory `~/qnx800`.
3. Deploy the non-commercial license when asked. The license config ends up in `~/.qnx/license`.

That provides `qcc`, the Neutrino headers and `mkqnximage`.

## 4. Load the toolchain

Run this in every new shell:

```bash
source ~/qnx800/qnxsdp-env.sh
echo "$QNX_HOST"     # ~/qnx800/host/linux/x86_64
qcc -V               # lists 12.2.0,gcc_ntox86_64 (default)
```

## 5. Hello-world sanity check

```bash
qcc -Vgcc_ntox86_64 -o hello examples/hello.c
file hello           # ... interpreter /usr/lib/ldqnx-64.so.2
```

In the guest (section 8), it prints `hello from blurtrigger sanity check`. Don't copy a `make posix` binary to the guest. That one is a Linux ELF.

## 6. Host packages

```bash
sudo apt-get install -y qemu-system-x86 qemu-utils
```

That is all this flow needs. Section 8 uses QEMU user-mode networking, so no bridge, libvirt or `dnsmasq` setup is involved. `mkqnximage --run` instead expects a `virbr0`/`br0` bridge (its `check-net` script), which needs root network configuration. That path was not used here.

KVM: if `/dev/kvm` exists and is writable, the boot script uses it. Here it did not exist, so QEMU ran with TCG, which is full software emulation. That is much slower, and timer latencies are inflated (see the README).

## 7. Build the QEMU x86_64 image

The ssh key goes into the image so `root` can log in without a password. Keep the key outside the image directory, because `mkqnximage` refuses to build in a non-empty directory unless you pass `--force`.

```bash
mkdir -p ~/qnxkeys
ssh-keygen -q -t ed25519 -N '' -f ~/qnxkeys/vmkey

mkdir -p ~/qnxvm && cd ~/qnxvm
source ~/qnx800/qnxsdp-env.sh
mkqnximage --noprompt --type=qemu --arch=x86_64 \
    --ssh-ident=$HOME/qnxkeys/vmkey.pub --graphics=no --cpu=2 --ram=1G
```

That takes a few seconds and writes `output/ifs.bin` and `output/disk-qemu.vmdk`. The stock image boots `startup-x86 -zz` (8254 timer) with a 1 ms tick.

## 8. Boot the guest headless

From the repo:

```bash
scripts/qemu_user_net.sh ~/qnxvm
```

It runs, in effect:

```bash
qemu-system-x86_64 -smp 2 -cpu max -m 1G \
  -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 \
  -device virtio-net-pci,netdev=net0,mac=<OPT_MACADDR from output/options> \
  -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
  -kernel output/ifs.bin -display none -serial file:output/qemu.out \
  -pidfile output/qemu.pid -daemonize
```

With KVM it uses `-enable-kvm -cpu host` instead of `-cpu max`. Under TCG, `output/qemu.out` shows `Startup complete` after about 30 to 45 s. Then:

```bash
ssh -i ~/qnxkeys/vmkey -p 2222 root@127.0.0.1 'uname -a; pidin info'
# QNX noname 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
```

Stop it with `kill $(cat ~/qnxvm/output/qemu.pid)`.

`/tmp` in the guest is small. Use `/data/home/root` (about 60 MB free) for the binary and CSVs. Use `scp -O`, the legacy scp protocol, against the guest.

## 9. Build for QNX

```bash
cd /path/to/qnx-blur-free-trigger
source ~/qnx800/qnxsdp-env.sh
make qnx
# qcc -Vgcc_ntox86_64 -std=c11 -D_QNX_SOURCE -Wall -Wextra -O2 -o blurtrigger src/*.c -lm
file blurtrigger     # interpreter /usr/lib/ldqnx-64.so.2
```

It builds with no warnings.

## 10. Run both modes in the guest, collect, plot

```bash
SSH_KEY=~/qnxkeys/vmkey DURATION=60 LOAD=2 \
LABEL="QNX 8.0 in QEMU (TCG), x86_64" scripts/run_qnx_guest.sh
```

It copies `blurtrigger` to `/data/home/root/`, then runs, one mode at a time:

```sh
./blurtrigger --mode rt    --duration 60 --load 2 --churn --seed 1 --out qnx/rt.csv    2> qnx/rt.log
./blurtrigger --mode naive --duration 60 --load 2 --churn --seed 1 --out qnx/naive.csv 2> qnx/naive.log
```

During each run it records `pidin -p blurtrigger -F '%a %b %h %p %J %B'`. Afterwards it copies `qnx/*` to `results/qnx/` and runs `scripts/plot_jitter.py`, which writes `summary.txt`, `error_hist.png` and `omega_compare.png`. `LOAD=2` matches the 2 guest vCPUs.

What to check:

- `results/qnx/rt.log` has `trigger_rt sched=SCHED_FIFO:63` and `flight_sim sched=SCHED_FIFO:40`.
- `results/qnx/pidin_rt.txt` shows `trigger_rt 63f` and `flight_sim 40f`, with `load_gen` at `10o`.

The checked-in `results/qnx/` came from the same commands, with `pidin` taken by hand at about t = 20 s plus a short extra run with thread names.

## 11. Build matrix

| Command | Where it runs | Needs SDP |
| --- | --- | --- |
| `make posix` or `make` when `QNX_HOST` is unset | Linux, gcc, timerfd, `clock_gettime` | no |
| `make` or `make qnx` when `QNX_HOST` is set | `qcc -Vgcc_ntox86_64` | yes |
| `scripts/qemu_user_net.sh`, `scripts/run_qnx_guest.sh` | QNX 8.0 guest in QEMU | yes (image from `mkqnximage`) |
