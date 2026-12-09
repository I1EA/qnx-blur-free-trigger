# Video script (under 3 minutes)

Target length: 2 minutes 50 seconds. One take, screen recording plus a short voice track. Say the numbers you actually measured. If the QEMU guest is not up, show the Linux posix run and say that those numbers are from Linux.

## 0:00–0:18 — Problem

**Shot:** A micro-drone hovering, or a still photo of one, then a simple sketch of a camera on the body. Cut to a plot of `|sin|` with a dot landing halfway up the slope.

**Say:** A micro-drone never sits perfectly still. The body wobbles, and the angular rate keeps crossing through a minimum, a short still moment. If the camera is fired on a fixed schedule, that shot often lands while the body is still turning. The lateness is timing error, and timing error is motion blur. A heavier gimbal would push the moment around. It would also add weight this airframe does not have.

## 0:18–0:38 — Idea

**Shot:** Title card: "Still-moment trigger. No added weight." Then the README pitch, scrolled just enough to show the one-sentence claim.

**Say:** This project fires the capture at the angular-velocity minimum. It is software on the flight computer. No extra sensor, no extra board, no extra grams. What it removes is timing error on the trigger. The frame can still blur, because the body is still rotating during the exposure. The part that came from shooting at the wrong instant is the part this trigger takes out.

## 0:38–1:02 — Architecture

**Shot:** The mermaid diagram in `README.md`. Point at each box as you name it.

**Say:** Three pieces. The plant is a 1 millisecond QNX timer publishing angular rate and its derivative through a seqlock. The realtime trigger, priority 63, has its own 1 kilohertz pulse, predicts the next minimum, and sleeps with `clock_nanosleep` on an absolute monotonic time. Capture stamps that instant with `ClockCycles`, toggles a virtual GPIO in shared memory, and writes a CSV row. Next to it, the same prediction running at normal priority with `usleep` polling, so the histogram has a baseline. A load generator keeps the other cores busy.

## 1:02–1:38 — Live run

**Shot:** Terminal. If QEMU is up: `uname -a` inside the guest, then the `rt` command, then `pidin` showing priority 63. If QEMU is not up: the Linux command, and a caption on screen that reads "Linux posix build, SCHED_FIFO not available".

**Say:** Here is a 60 second run with CPU load. Realtime mode asks for `SCHED_FIFO` at priority 63, arms a 1 kilohertz pulse, and writes `results/rt.csv`. The baseline is the same binary, `--mode naive`. On a QNX guest the priority sticks. On this Linux recording, say so if the kernel refused `SCHED_FIFO`. The virtual pin is a shared-memory object, `/dev/shmem/gpio_cam` on QNX and `/dev/shm/gpio_cam` on Linux. Nothing is plugged into a real drone.

## 1:38–2:10 — Histogram

**Shot:** `results/error_hist.png`, then `results/omega_compare.png`. Leave the p50 / p99 / max table readable for a full second.

**Say:** Each capture logs the time it aimed for and the time it actually fired. The realtime absolute sleep sits on a few microseconds. The `usleep` poll sits hundreds of microseconds later, about one poll period. The second plot is the angular rate at the trigger against the true minimum of the wobble. Lower means the shot landed closer to the still moment. The pixel column is an estimate, rate times exposure times focal length in pixels, not a photo we graded.

## 2:10–2:35 — QNX, by file

**Shot:** The "Where QNX is used" table, then a two-second flash of `src/trigger_rt.c` on the `clock_nanosleep` call and `src/port.c` on `MsgReceivePulse`.

**Say:** The realtime path is Neutrino on purpose. `SCHED_FIFO` 63 through `pthread_attr_setschedparam` and `SchedSet`. A pulse timer delivered with `MsgReceivePulse`. `ClockCycles` and `cycles_per_sec` for the stamp. An absolute `clock_nanosleep`. A shared-memory GPIO. The Linux port keeps those calls behind `#ifdef __QNX__` so the same prediction can be measured without the SDP.

## 2:35–2:50 — Close

**Shot:** End card with the one-line claim and the deadline context: QNX Global Hackathon, Robotics and Medical, Devpost.

**Say:** The trigger removes timing error, and it does it with code instead of mass. Residual rotation during the exposure is still there. Next measurement is the same binary inside a QNX 8 QEMU guest, where priority 63 is real.
