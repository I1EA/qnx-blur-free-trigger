# Still-moment camera trigger for micro-drones

A software-only, hard realtime camera trigger for QNX 8.0. It fires image capture at the angular-velocity minimum of a micro-drone's wobble, the short still moment, so timing error stops adding motion blur. No extra sensor, no extra board, and no added weight: the trigger is a thread on the flight computer the aircraft already flies.

The plant in this repo is simulated. It runs in QEMU, or on Linux through a posix port of the same sources. There is no physical drone.

What the trigger removes is timing error on the shot. Residual rotation during the exposure is still in the frame. The pixel numbers below are an estimate of that leftover rate, not a grade of a photograph.

Hackathon: QNX Global Hackathon, Robotics & Medical, Devpost. Deadline 15 December 2026, 2:00 PM ET.

## How it works

The body rate is

```text
ω(t) = A · |sin(2π f t)| + gaussian noise
```

The clean signal is zero at `t = k / (2 f)`. Module A publishes `ω`, `dω/dt`, and a timestamp every 1 ms. Module B predicts the next minimum (rate below a threshold and a negative derivative, extrapolated over a 4 ms horizon, with the smoother's group delay removed) and sleeps until that absolute time. Module C stamps the wake, toggles a virtual GPIO, and appends a CSV row.

```mermaid
flowchart LR
  load["load_gen<br/>normal priority"]
  sim["flight_sim<br/>1 ms timer"]
  state["seqlock<br/>ω, dω/dt, t"]
  rt["trigger_rt<br/>SCHED_FIFO 63<br/>1 kHz pulse<br/>absolute high-res timer"]
  naive["trigger_naive<br/>SCHED_OTHER<br/>usleep poll"]
  cap["capture<br/>ClockCycles or clock_gettime"]
  gpio["shm gpio_cam"]
  csv["CSV log"]

  sim --> state
  state --> rt
  state --> naive
  rt --> cap
  naive --> cap
  cap --> gpio
  cap --> csv
  load -.-> rt
  load -.-> naive
```

Two modes, one prediction function:

| Mode | Schedule | Wake |
| --- | --- | --- |
| `--mode rt` | `SCHED_FIFO` priority 63 | own 1 kHz timer pulse, then an absolute wait: on QNX a one-shot high-resolution timer (`TIMER_TOLERANCE` 1 ns, armed `TIMER_ABSTIME`); on Linux `clock_nanosleep(..., TIMER_ABSTIME, ...)` |
| `--mode naive` | `SCHED_OTHER` | `usleep(1000)` poll, shot taken on the first wake at or after the target |

`src/load_gen.c` starts N busy threads at normal priority, with optional memory and file churn (`--churn`), so the wait is measured with the CPUs occupied.

## Build

QNX, after [docs/setup.md](docs/setup.md) (`source ~/qnx800/qnxsdp-env.sh` so `QNX_HOST` is set):

```bash
make          # or: make qnx
# qcc -Vgcc_ntox86_64 -std=c11 -D_QNX_SOURCE -Wall -Wextra -O2 -o blurtrigger ...
```

Linux, no SDP:

```bash
make posix    # also the default when QNX_HOST is unset
```

The posix port is the same C. QNX-only calls are behind `#ifdef __QNX__`. Pulses become `timerfd`. `ClockCycles` becomes `clock_gettime`. `/dev/shmem/gpio_cam` becomes `/dev/shm/gpio_cam`. The realtime thread still requests `SCHED_FIFO` 63. If that returns `EPERM` it runs at `SCHED_OTHER` and prints the fallback. On Linux it also sets timer slack to 1 ns (`prctl PR_SET_TIMERSLACK`) so the absolute sleep is not deferred by the default 50 µs slack. QNX has no timer slack; that call is not compiled there.

## Run

```bash
./blurtrigger --mode rt --duration 60 --load 4 --churn --seed 1 --out results/rt.csv
./blurtrigger --mode naive --duration 60 --load 4 --churn --seed 1 --out results/naive.csv
```

Both modes for 60 s, then the plots:

```bash
scripts/run_demo.sh
```

CSV columns:

```text
mode,t_target_ns,t_actual_ns,error_ns,omega_at_capture,omega_min_true
```

`error_ns` is `t_actual - t_target`. Positive means the trigger fired late. `omega_at_capture` is the clean plant rate at `t_actual`. `omega_min_true` is the clean rate at the nearest valley, which is 0 for this wobble.

### Blur estimate

```text
blur_px ≈ (omega_at_capture - omega_min_true) · exposure_s · focal_px_per_rad
exposure_s          = 0.008
focal_px_per_rad    = 4000 / (π/3) ≈ 3819.7
```

That focal length is a 4000 pixel sensor across a 60 degree horizontal field of view. The product treats angular rate as constant during the exposure. It does not integrate the rate ramp while the frame is open, and it is not a measured image. `scripts/plot_jitter.py` applies it and labels the figure as an estimate.

## Where QNX is used

| Facility | File | Function |
| --- | --- | --- |
| `SCHED_FIFO` 63 via `pthread_attr_setschedparam`, and `SchedSet` on QNX | `src/port.c`, called from `src/trigger_rt.c` | `port_thread_create`, `port_raise_fifo` |
| Plant thread at `SCHED_FIFO` 40, below the trigger | `src/flight_sim.c` | `flight_sim_start`, `flight_thread` |
| `timer_create` + `SIGEV_PULSE` on a private channel, pulse priority = receiving thread's priority (63 or 40) | `src/port.c` | `port_timer_create` |
| `MsgReceivePulse` | `src/port.c` | `port_timer_wait` |
| `TimerTimeout` to drain pulses queued during the absolute sleep | `src/port.c` | `port_timer_drain` |
| `ClockCycles` and `SYSPAGE_ENTRY(qtime)->cycles_per_sec` | `src/port.c` | `port_now_ns` |
| Absolute wake at `t_target`: one-shot high-resolution timer, `timer_settime(TIMER_TOLERANCE, 1 ns)` then `timer_settime(TIMER_ABSTIME)`, pulse via `MsgReceivePulse` | `src/port.c`, called from `src/trigger_rt.c` | `port_timer_create`, `port_sleep_until_ns`, `trigger_rt_thread` |
| `shm_open("/gpio_cam")` → `/dev/shmem/gpio_cam` | `src/capture.c` | `capture_open`, `capture_fire` |
| 1 ms plant, seqlock snapshot of ω, dω/dt, timestamp | `src/flight_sim.c` | `flight_thread`, `publish`, `flight_read` |
| Same prediction for both modes | `src/predictor.c` | `predictor_step` |
| Baseline: `SCHED_OTHER` and `usleep(1000)` polling | `src/trigger_naive.c` | `trigger_naive_thread` |
| CPU load at normal priority | `src/load_gen.c` | `load_thread` |

Headers used by the QNX side: `sys/neutrino.h`, `sys/syspage.h`, `sys/siginfo.h`, plus `sys/netmgr.h` for `ND_LOCAL_NODE`.

## Results — Linux posix, this machine

These numbers are from `scripts/run_demo.sh` on the Linux posix build. They are **not** a QNX measurement. `SCHED_FIFO` was requested and refused.

<!-- RESULTS_START -->
Host: Linux 6.18.67+ PREEMPT, 4 CPUs, gcc 13. Command: `scripts/run_demo.sh` (60 s, `--load 4 --churn --seed 1`). `chrt -f 63` returned `EPERM`, including under `sudo`, so both threads ran `SCHED_OTHER`. The realtime thread still used `clock_nanosleep` with `TIMER_ABSTIME` and a 1 ns timer slack. The baseline polled with `usleep(1000)`. Logs: `results/rt.log`, `results/naive.log`, `results/environment.txt`.

360 captures in each mode, one per valley of a 3 Hz sine (minima at 6 Hz).

| Mode | Events | Error p50 | Error p99 | Error max | ω at capture p50 | Est. blur p50 | Est. blur p99 | Est. blur max |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| rt | 360 | 3.5 µs | 8.5 µs | 12.1 µs | 0.00352 rad/s | 0.11 px | 0.46 px | 8.25 px |
| naive | 360 | 467 µs | 1052 µs | 4152 µs | 0.0484 rad/s | 1.48 px | 5.40 px | 15.3 px |

Source: `results/summary.txt` (numpy percentiles). Error is `t_actual - t_target`.

The absolute sleep lands within 12 µs of the time it aimed at. The 1 ms poll lands about half a poll period late, p50 467 µs. That is the timing error removed from the trigger. Typical rate at the shot drops from 0.048 rad/s to 0.0035 rad/s, and the estimated blur at the median drops from 1.48 px to 0.11 px under the model above.

Two realtime shots (of 360) still caught the body at about 0.27 rad/s. Their timing error was about 3.5 µs, so the sleep hit the instant the predictor asked for, and that instant sat off the valley. Those two rows produce the 8.25 px maximum. The p99 of 0.46 px is the typical tail.
<!-- RESULTS_END -->

Plots: `results/error_hist.png`, `results/omega_compare.png`.

## Results — QNX 8.0 in QEMU (TCG), x86_64

Measured on 9 December 2026 with the `qcc` binary from this repo inside a stock `mkqnximage --type=qemu --arch=x86_64` guest. Steps: [docs/setup.md](docs/setup.md). Files: `results/qnx/`.

Guest: QNX 8.0.0 (`uname -a`: `QNX noname 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64`), 2 vCPU, 1 GiB, 1 ms system tick. Host: QEMU 10.0.13 with TCG (software emulation, no `/dev/kvm`). Command in the guest, 60 s per mode, one mode at a time:

```sh
./blurtrigger --mode rt    --duration 60 --load 2 --churn --seed 1 --out qnx/rt.csv
./blurtrigger --mode naive --duration 60 --load 2 --churn --seed 1 --out qnx/naive.csv
```

`--load 2` keeps both vCPUs busy with normal-priority threads plus file churn.

| Mode | Events | Error p50 | Error p99 | Error max | ω at capture p50 | Est. blur p50 | Est. blur p99 | Est. blur max |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| rt | 359 | 35.7 µs | 198 µs | 454 µs | 0.00787 rad/s | 0.24 px | 3.1 px | 7.9 px |
| naive | 333 | 1641 µs | 4666 µs | 5968 µs | 0.124 rad/s | 3.78 px | 10.7 px | 14.8 px |

Source: `results/qnx/summary.txt` (numpy percentiles). The program's own `result` lines are in `results/qnx/rt.log` and `results/qnx/naive.log`. Plots: `results/qnx/error_hist.png`, `results/qnx/omega_compare.png`.

On this guest the realtime trigger's median timing error is about 46 times smaller than the polling baseline's, and its worst case is about 13 times smaller. Under load, the baseline also missed 26 of the valleys the realtime path caught (333 vs 359 shots).

Priority, from `pidin` during the runs (`results/qnx/pidin_rt.txt`, `results/qnx/pidin_naive.txt`):

```text
     pid tid thread name          prio STATE          Blocked
 1798166   2 flight_sim            40f RECEIVE        1
 1798166   3 load_gen              10o RUNNING
 1798166   4 load_gen              10o RUNNING
 1798166   5 trigger_rt            63f RECEIVE        2
```

`63f` is priority 63, `SCHED_FIFO`. In naive mode the same thread shows as `trigger_naive 10o`. stderr also prints `trigger_rt sched=SCHED_FIFO:63`.

**About emulation.** This is an emulator, not hardware. Under TCG every guest instruction is translated in software, and timer interrupts are delivered on the emulator's schedule, so the absolute numbers are much worse than real silicon. In the guest, one `clock_gettime` step takes about 25 to 60 µs. Treat the microsecond values as an upper bound for this setup, and the rt vs naive ratio as the result. The Linux table above and this one are different environments and should not be compared line by line.

**Two QNX-specific fixes these numbers depend on** (both found in the guest, both in `src/port.c`):

1. Timer pulses were created with `SIGEV_PULSE_PRIO_INHERIT`. A QNX thread that receives a pulse runs at the pulse's priority, so `pidin` showed `trigger_rt` and `flight_sim` at `10f` instead of 63 and 40. Under `--load 2` the trigger then fired only 1 to 2 times in 5 s check runs, instead of about 30. The pulse priority is now the receiving thread's priority.
2. `clock_nanosleep` on QNX rounds an absolute wake up to the next 1 ms tick. With priorities fixed, the error was still p50 654 µs (8 s check run). A small timer probe in the same guest put `clock_nanosleep` and plain or `TIMER_PRECISE` timers at a mean of about 0.7 ms late. The documented QNX high-resolution timer (set `TIMER_TOLERANCE` below the tick before arming) put it at about 0.15 to 0.29 ms. The rt path now uses that timer on QNX. The Linux build still uses `clock_nanosleep`.

## Docs

- [docs/setup.md](docs/setup.md) — myQNX account, free non-commercial license, SDP 8.0, QEMU image, copy, run
- [docs/video-script.md](docs/video-script.md) — under three minutes
- [docs/submission.md](docs/submission.md) — Devpost text

## License

MIT. See [LICENSE](LICENSE).
