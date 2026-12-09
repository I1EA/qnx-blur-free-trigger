# Video script (under 3 minutes)

Target length: 2 minutes 50 seconds. One take, screen recording plus a short voice track. Say the numbers you actually measured. The QNX numbers come from QEMU with TCG emulation (`results/qnx/`), so say "in an emulator" when you quote them.

## 0:00–0:18 — Problem

**Shot:** A micro-drone hovering, or a still photo of one, then a simple sketch of a camera on the body. Cut to a plot of `|sin|` with a dot landing halfway up the slope.

**Say:** A micro-drone never sits perfectly still. The body wobbles, and the angular rate keeps crossing through a minimum, a short still moment. If the camera is fired on a fixed schedule, that shot often lands while the body is still turning. The lateness is timing error, and timing error is motion blur. A heavier gimbal would push the moment around. It would also add weight this airframe does not have.

## 0:18–0:38 — Idea

**Shot:** Title card: "Still-moment trigger. No added weight." Then the README pitch, scrolled just enough to show the one-sentence claim.

**Say:** This project fires the capture at the angular-velocity minimum. It is software on the flight computer. No extra sensor, no extra board, no extra grams. What it removes is timing error on the trigger. The frame can still blur, because the body is still rotating during the exposure. The part that came from shooting at the wrong instant is the part this trigger takes out.

## 0:38–1:02 — Architecture

**Shot:** The mermaid diagram in `README.md`. Point at each box as you name it.

**Say:** Three pieces. The plant is a 1 millisecond QNX timer publishing angular rate and its derivative through a seqlock. The realtime trigger, priority 63, has its own 1 kilohertz pulse, predicts the next minimum, and waits on a QNX high-resolution timer armed for that absolute monotonic time. Capture stamps that instant with `ClockCycles`, toggles a virtual GPIO in shared memory, and writes a CSV row. Next to it, the same prediction running at normal priority with `usleep` polling, so the histogram has a baseline. A load generator keeps the other cores busy.

## 1:02–1:38 — Live run

**Shot:** Terminal. QEMU guest (`scripts/qemu_user_net.sh ~/qnxvm`, then ssh): `uname -a`, then the `rt` command, then `pidin -p blurtrigger -F '%a %b %h %p %J %B'` showing `trigger_rt 63f`.

**Say:** Here is a 60 second run with CPU load. Realtime mode asks for `SCHED_FIFO` at priority 63, arms a 1 kilohertz pulse, and writes `results/rt.csv`. The baseline is the same binary, `--mode naive`. In the QNX guest, `pidin` shows the trigger at 63 FIFO, above the load threads at 10. The virtual pin is a shared-memory object, `/dev/shmem/gpio_cam` on QNX and `/dev/shm/gpio_cam` on Linux. Nothing is plugged into a real drone.

## 1:38–2:10 — Histogram

**Shot:** `results/qnx/error_hist.png`, then `results/qnx/omega_compare.png`. Leave the p50 / p99 / max table readable for a full second.

**Say:** Each capture logs the time it aimed for and the time it actually fired. In the QNX guest, under emulation and full CPU load, the realtime trigger lands about 36 microseconds after its target at the median. The `usleep` poll lands about 1.6 milliseconds late, roughly 46 times worse. Real hardware would be faster for both. The gap is the point. The second plot is the angular rate at the trigger against the true minimum of the wobble. Lower means the shot landed closer to the still moment. The pixel column is an estimate, rate times exposure times focal length in pixels, not a photo we graded.

## 2:10–2:35 — QNX, by file

**Shot:** The "Where QNX is used" table, then a two-second flash of `src/trigger_rt.c` on the `port_sleep_until_ns` call and `src/port.c` on the `TIMER_TOLERANCE` high-resolution timer and `MsgReceivePulse`.

**Say:** The realtime path is Neutrino on purpose. `SCHED_FIFO` 63 through `pthread_attr_setschedparam` and `SchedSet`. A pulse timer delivered with `MsgReceivePulse`. `ClockCycles` and `cycles_per_sec` for the stamp. An absolute high-resolution timer, because a plain `clock_nanosleep` on QNX waits for the next 1 millisecond tick. A shared-memory GPIO. The Linux port keeps those calls behind `#ifdef __QNX__` so the same prediction can be measured without the SDP.

## 2:35–2:50 — Close

**Shot:** End card with the one-line claim and the deadline context: QNX Global Hackathon, Robotics and Medical, Devpost.

**Say:** The trigger removes timing error, and it does it with code instead of mass. Residual rotation during the exposure is still there. Next measurement is the same binary on real hardware instead of an emulator.
