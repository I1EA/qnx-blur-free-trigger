# QNX 8.0 setup and QEMU run

This is the path from a free non-commercial QNX account to running `blurtrigger` in a QNX 8.0 x86_64 guest under QEMU. The posix build (`make posix`) does not need any of it.

**What was verified in this workspace:** `make posix`, a 60 s Linux run of both modes, and the plot script. See the root README for those numbers.

**What was not verified here:** every step below that needs a myQNX login or the QNX Software Development Platform. This environment has no QNX SDP, no `qcc`, and no QEMU guest. The commands match the public QNX SDP 8.0 `mkqnximage` utility reference and the current QNX Software Center install flow. Treat them as a procedure to follow on a machine where you can log in, and expect small UI differences in myQNX.

## 1. Account and non-commercial license

Not verified in this workspace.

1. Create a myQNX account at <https://myqnx.com>.
2. Open the QNX Everywhere page at <https://www.qnx.com/products/everywhere/> and request the free non-commercial license. QNX Everywhere covers non-commercial use, including learning and hobby projects. The license is attached to the myQNX account.
3. Confirm the license shows up on the account before installing. QNX Software Center will not install the SDP without it.

The exact button labels on myQNX change. The requirement does not: a myQNX account plus a non-commercial (or commercial) license entitlement for SDP 8.0.

## 2. QNX Software Center on Linux

Not verified in this workspace.

1. From the myQNX downloads area, download the QNX Software Center installer for Linux. The file name looks like `qnx-setup-<version>-linux.run`.
2. Install it:

```bash
cd ~/Downloads
chmod +x qnx-setup-*-linux.run
./qnx-setup-*-linux.run
```

3. Sign in with the myQNX account when the Software Center asks.

## 3. Install SDP 8.0

Not verified in this workspace.

1. In QNX Software Center, choose **Add Installation**.
2. Select **QNX Software Development Platform 8.0**.
3. Accept the default install directory `~/qnx800` unless you have a reason to put it elsewhere.

That install provides `qcc`, the Neutrino headers (`sys/neutrino.h`, `sys/syspage.h`, `sys/siginfo.h`), and `mkqnximage`.

## 4. Load the toolchain

Not verified in this workspace. Run this in every new shell:

```bash
source ~/qnx800/qnxsdp-env.sh
```

The script sets `QNX_HOST` and `QNX_TARGET` and puts the host tools on `PATH`. Check the compiler:

```bash
echo "$QNX_HOST"
qcc -V
```

You want a target line like `gcc_ntox86_64`. This repo's QNX build is:

```bash
qcc -Vgcc_ntox86_64
```

which is what `make` / `make qnx` runs when `QNX_HOST` is set.

## 5. Hello-world sanity check on the host

Not verified against `qcc` in this workspace (no SDP). The source is `examples/hello.c`. On a machine with the environment sourced:

```bash
qcc -Vgcc_ntox86_64 -o hello examples/hello.c
file hello
```

`file` should describe an ELF executable for QNX, not a Linux executable. Do not copy a `make posix` binary to the guest: that one is a Linux ELF and will not run under Neutrino.

A Linux-only compiler check, which does run in this workspace, is:

```bash
gcc -o /tmp/hello examples/hello.c && /tmp/hello
```

That only proves the source is trivial C. It does not prove the QNX toolchain.

## 6. Host packages for QEMU

Not verified in this workspace. On Ubuntu the image tooling expects QEMU and libvirt:

```bash
sudo apt update
sudo apt install qemu-system-x86 qemu-utils libvirt-clients libvirt-daemon-system \
    net-tools bridge-utils dnsmasq
sudo usermod -aG kvm,libvirt "$USER"
```

Log out and back in so the group membership applies. Then:

```bash
virsh --connect qemu:///system net-list --all
```

If the `default` network is inactive:

```bash
sudo virsh net-start default
sudo virsh net-autostart default
```

`mkqnximage` uses that network so the guest gets an address you can `ssh` and `scp` to.

## 7. Build the QEMU x86_64 image

Not verified in this workspace. From a shell where `qnxsdp-env.sh` has been sourced:

```bash
mkdir -p ~/qnx-target
cd ~/qnx-target
~/qnx800/host/common/mkqnximage/qemu/check-net
mkqnximage --type=qemu --arch=x86_64
```

Useful variants, both from the SDP 8.0 `mkqnximage` reference:

```bash
# Rebuild from scratch if a previous image looks stale.
mkqnximage --type=qemu --arch=x86_64 --clean

# Install your ssh public key so root login does not need a password.
mkqnximage --type=qemu --arch=x86_64 --ssh-ident="$HOME/.ssh/id_ed25519.pub"
```

The image is written under the current directory (`output/` and `local/`). One directory holds one image.

## 8. Boot the guest

Not verified in this workspace.

```bash
cd ~/qnx-target
source ~/qnx800/qnxsdp-env.sh
mkqnximage --run
```

Wait until the console prints that startup is complete. The stock image starts `sshd`. The console is already a shell; there is no login prompt on that serial console.

Headless boot, if you do not want the console in the foreground:

```bash
mkqnximage --run=-h
```

Stop the guest from another shell, in the same directory, with the environment sourced:

```bash
mkqnximage --stop
```

On the QEMU console, `Ctrl-a` then `x` also stops QEMU.

In the guest shell, a second sanity check (not verified here):

```text
uname -a
pidin info
```

`uname` should identify QNX. `pidin` is the Neutrino process list.

## 9. Copy the binary

Not verified in this workspace. Build on the host against the SDP, not with `make posix`:

```bash
cd /path/to/qnx-blur-free-trigger
source ~/qnx800/qnxsdp-env.sh
make qnx
file blurtrigger
```

From the image directory, ask `mkqnximage` for the guest address. It waits until the guest is up:

```bash
cd ~/qnx-target
IP=$(mkqnximage --getip)
echo "$IP"
```

The stock image has user `root` with password `root` (also `qnxuser` / `qnxuser`). Copy and run:

```bash
scp blurtrigger "root@${IP}:/tmp/blurtrigger"
ssh "root@${IP}" "chmod +x /tmp/blurtrigger && /tmp/blurtrigger --help"
```

If you passed `--ssh-ident` when building the image, `ssh` uses that key and does not prompt.

A shared host directory is not part of the stock `mkqnximage --type=qemu` flow and was not verified. Use `scp`. The guest path for the virtual GPIO, once the program runs, is `/dev/shmem/gpio_cam` (`shm_open("/gpio_cam")`).

## 10. Run the trigger in the guest

Not verified in this workspace.

```bash
ssh "root@${IP}" "/tmp/blurtrigger --mode rt --duration 60 --load 2 --churn --seed 1 --out /tmp/rt.csv"
ssh "root@${IP}" "/tmp/blurtrigger --mode naive --duration 60 --load 2 --churn --seed 1 --out /tmp/naive.csv"
scp "root@${IP}:/tmp/rt.csv" results/qnx-rt.csv
scp "root@${IP}:/tmp/naive.csv" results/qnx-naive.csv
```

On the guest, `rt` should print `trigger_rt sched=SCHED_FIFO:63`. That is the line this Linux VM could not produce (`chrt -f 63` returns `EPERM` here, including as root).

Copy the CSVs back and plot them on the host with the same script, and label the figure as a QNX QEMU run:

```bash
python3 scripts/plot_jitter.py \
    --rt results/qnx-rt.csv \
    --naive results/qnx-naive.csv \
    --out-dir results/qnx \
    --label "QNX 8.0 QEMU"
```

Put those percentiles in the README section reserved for QNX numbers. Do not reuse the Linux posix table for that section.

While it runs, `pidin` on the guest should show `trigger_rt` at priority 63 and `load_gen` at normal priority. That check was not performed here.

## 11. Build matrix

| Command | Where it runs | Needs SDP |
| --- | --- | --- |
| `make posix` or `make` when `QNX_HOST` is unset | Linux, gcc, timerfd, `clock_gettime` | no |
| `make` or `make qnx` when `QNX_HOST` is set | `qcc -Vgcc_ntox86_64` | yes |
| guest `/tmp/blurtrigger --mode rt` | QNX Neutrino in QEMU | yes |
