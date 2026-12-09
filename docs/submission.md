# Devpost submission

QNX Global Hackathon. Category: Robotics & Medical. Deadline: 15 December 2026, 2:00 PM ET.

Project name: Still-moment camera trigger for micro-drones.

## Inspiration

Micro-drones wobble. The angular rate of the body passes through a minimum many times a second, a short still moment, and then climbs again. A camera fired from a normal timer often opens while that rate is already on the way back up. The miss is timing error, and the timing error shows up as motion blur.

The usual fixes add hardware: a gimbal, a faster sensor, a second processor. On a micro-drone every gram is already spoken for. QNX is built for the other kind of fix. A hard realtime thread can wait for a known instant and hit it, with the camera the aircraft already carries.

## What it does

`blurtrigger` is a software-only camera trigger. A simulated flight plant publishes angular rate

```text
ω(t) = A · |sin(2π f t)| + noise
```

and a derivative, on a 1 ms timer. A realtime thread predicts the next minimum, computes an absolute target time, waits for it (on QNX a one-shot high-resolution timer, on Linux `clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, ...)`), and then calls `capture()`. Capture records a high-resolution timestamp, toggles a virtual GPIO in shared memory, and appends a CSV row.

A second mode runs the same prediction at normal scheduling priority and waits with `usleep` polling. The gap between the two CSV files is the timing error the realtime path takes out of the trigger.

There is no drone in the loop. The plant is a formula, the GPIO is a shared-memory object (`/dev/shmem/gpio_cam` on QNX, `/dev/shm/gpio_cam` on Linux), and the run fits in QEMU. Nothing in the design adds a board, a sensor, or weight.

The CSV is `mode, t_target_ns, t_actual_ns, error_ns, omega_at_capture, omega_min_true`. `error_ns` is the trigger's lateness against the time it aimed at. `omega_at_capture` is the clean body rate at that instant, compared with the true minimum of the wobble. A plot turns the extra rate into an estimated blur in pixels,

```text
blur_px ≈ ω_err · exposure · focal_px
```

with an 8 ms exposure and a 4000 pixel sensor across a 60 degree horizontal field of view. That figure is an estimate. It treats the rate as constant during the exposure, and a value near zero does not mean a sharp photograph. Rate still changes while the exposure is open. The quantity the project removes is the timing error on the trigger.

## How we built it

One C11 binary, two build targets.

- **QNX 8.0:** `qcc -Vgcc_ntox86_64` when `QNX_HOST` is set. The realtime thread is `SCHED_FIFO` priority 63 (`pthread_attr_setschedparam` and `SchedSet`). The plant and the trigger each have a `timer_create` pulse delivered through `MsgReceivePulse`, with the pulse priority set to the receiving thread's priority. The absolute wake is a second, one-shot timer made high-resolution with `TIMER_TOLERANCE` (1 ns) and armed with `TIMER_ABSTIME`, because `clock_nanosleep` on QNX rounds up to the 1 ms tick. Timestamps on QNX come from `ClockCycles()` and `SYSPAGE_ENTRY(qtime)->cycles_per_sec`, aligned once to `CLOCK_MONOTONIC` so the absolute sleep and the log share a clock. The GPIO is `shm_open("/gpio_cam")`.
- **Linux posix:** `make posix` compiles the same files with gcc. `#ifdef __QNX__` swaps pulses for `timerfd`, `ClockCycles` for `clock_gettime`, and the shared-memory path to `/dev/shm`. The realtime thread still requests `SCHED_FIFO` 63. If the kernel returns `EPERM`, it keeps running at `SCHED_OTHER` and says so. On Linux it also sets timer slack to 1 ns so the absolute sleep is not coalesced by the default 50 µs slack.

A small load generator starts N busy threads at normal priority, with optional memory and file churn, so the run is not an idle-machine demo. `scripts/run_demo.sh` runs both modes for 60 s and `scripts/plot_jitter.py` writes the histograms. GitHub Actions builds the posix target and smoke-tests both modes.

`docs/setup.md` is the click-by-click path for QNX Everywhere, SDP 8.0, and `mkqnximage --type=qemu --arch=x86_64`. Those steps were run end to end on 9 December 2026: SDP 8.0, `qcc`, a stock `mkqnximage` image, and QEMU 10.0.13 with TCG (no KVM). `scripts/qemu_user_net.sh` and `scripts/run_qnx_guest.sh` repeat the guest run.

## Challenges

The comparison is only meaningful if both modes share the shot decision. Prediction lives in one function. Scheduling and the wait do not. Otherwise a "smarter" realtime mode would win for the wrong reason.

A raw difference of noisy rate samples is tens of rad/s² and swamps the valley. The plant publishes the analytic derivative of `A·|sin|` plus a modest noise term, which is what a short filtered gyro derivative looks like, and the trigger smooths that with an exponential average. The smoother lags the valley by `(1-α)/α` samples. Both modes subtract that group delay, so the aim stays on the still moment.

Linux is not Neutrino. On the machine that produced the checked-in CSVs, `chrt -f 63` fails with `EPERM` even as root, so those percentiles are a posix measurement of absolute sleep against `usleep` polling. They are labeled that way. They are not a QNX result.

The QNX guest found two bugs the Linux port could not. With `SIGEV_PULSE_PRIO_INHERIT`, a thread receiving the timer pulse drops to the pulse's priority, so `pidin` showed the trigger at 10 instead of 63. And `clock_nanosleep` on QNX lands on the 1 ms tick, about 0.65 ms late at the median. Fixing the pulse priority and switching to a QNX high-resolution timer took the guest median to about 36 µs. `pidin` now shows `trigger_rt 63f`.

Keeping the claim the same size as the evidence took as long as the timer code. The tool removes timing error from the trigger. It does not grade a photograph, and the pixel column is a documented estimate.

## Accomplishments

- A single binary, `--mode rt|naive`, with the QNX calls guarded so the posix port builds under gcc.
- A seqlock snapshot of rate, derivative, and time, so the plant never blocks the trigger.
- A virtual GPIO and a CSV schema a plot can read without a camera.
- A repeatable 60 s Linux run under CPU load, with p50 / p99 / max of the timing error and the rate-at-capture plot checked in. On that posix run, with `SCHED_FIFO` refused by the kernel, absolute-sleep error was 3.5 µs p50 / 8.5 µs p99 / 12.1 µs max, against 467 µs / 1052 µs / 4152 µs for the `usleep` poll (360 shots each). Those are Linux numbers, not QNX numbers.
- The same binary inside QNX 8.0 under QEMU (TCG emulation), 60 s per mode with both vCPUs loaded: realtime error 35.7 µs p50 / 198 µs p99 / 454 µs max, against 1641 µs / 4666 µs / 5968 µs for the poll (359 vs 333 shots). `pidin` shows `trigger_rt` at `63f`. Emulation inflates the absolute values. The ratio is the result.
- Setup, a video script, and this Devpost text.

## What we learned

An absolute monotonic sleep, taken from a priority where the scheduler will actually honor it, is the whole trick. The prediction can be shared with a baseline and the histograms still separate, which is how you know the win is the wait and not a second algorithm.

The still moment is real in the plant: the clean `|sin|` wobble is zero at `t = k / (2f)`. Hitting that instant removes the timing-error term. It leaves the exposure, the noise, and the rate change during the frame. Those belong in the write-up next to the histogram, or the histogram gets read as a promise it does not make.

QNX shows up in specific calls, not in the adjective "realtime". `SCHED_FIFO`, pulse timers, `MsgReceivePulse`, `ClockCycles`, an absolute high-resolution timer, and shared memory are the list, and each one has a file and a function.

## What's next

1. Run on real x86 or ARM hardware, or at least with KVM, to get latencies that are not dominated by emulation.
2. Point the plant at a real gyro over a QNX driver, and keep `capture()` as the edge that strobes the camera the board already has.
3. Integrate rate across the exposure, so the pixel estimate includes the ramp during the frame and not only the rate at the trigger instant.

## Built with

- C11
- QNX SDP 8.0 / Neutrino APIs (`qcc -Vgcc_ntox86_64`, `SCHED_FIFO`, pulse timers, `ClockCycles`, high-resolution timers, `shm_open`)
- POSIX port: gcc, pthreads, `timerfd`, `clock_nanosleep`
- QEMU 10.0.13 (TCG) with an image from `mkqnximage --type=qemu --arch=x86_64`
- Python 3, matplotlib, numpy
- GitHub Actions
