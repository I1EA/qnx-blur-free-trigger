#!/usr/bin/env python3
"""Plot trigger timing error and the estimated blur that error leaves behind.

blur_px ≈ omega_err * exposure_s * focal_px_per_rad

omega_err is the clean angular rate at the capture instant minus the clean
rate at the true valley (0 for this |sin| wobble), in rad/s.
exposure_s is 8 ms.
focal_px_per_rad is 4000 px across a 60 degree (pi/3 rad) horizontal field
of view, about 3819.7 px/rad.

The product treats that rate as constant during the exposure. It does not
integrate the rate ramp through the exposure, and it is not a measurement
of a photograph. A capture exactly at the valley scores about 0 px under
this estimate even though rate still climbs while the frame is open.
"""

import argparse
import csv
import math
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

EXPOSURE_S = 0.008
HFOV_RAD = math.pi / 3.0
SENSOR_PX = 4000.0
FOCAL_PX = SENSOR_PX / HFOV_RAD


def load_csv(path):
    error_ns = []
    omega = []
    omega_min = []
    with open(path, newline="") as handle:
        reader = csv.DictReader(handle)
        required = {
            "mode",
            "t_target_ns",
            "t_actual_ns",
            "error_ns",
            "omega_at_capture",
            "omega_min_true",
        }
        if reader.fieldnames is None or not required.issubset(set(reader.fieldnames)):
            raise SystemExit(f"{path} is missing the expected CSV columns")
        for row in reader:
            error_ns.append(int(row["error_ns"]))
            omega.append(float(row["omega_at_capture"]))
            omega_min.append(float(row["omega_min_true"]))
    if not error_ns:
        raise SystemExit(f"{path} has no capture rows")
    return {
        "error_us": np.asarray(error_ns, dtype=np.float64) / 1000.0,
        "error_ns": np.asarray(error_ns, dtype=np.float64),
        "omega": np.asarray(omega, dtype=np.float64),
        "omega_min": np.asarray(omega_min, dtype=np.float64),
    }


def blur_px(sample):
    omega_err = np.maximum(0.0, sample["omega"] - sample["omega_min"])
    return omega_err * EXPOSURE_S * FOCAL_PX


def pct(values, q):
    return float(np.percentile(values, q))


def row_stats(name, sample):
    err = sample["error_ns"]
    om = sample["omega"]
    blur = blur_px(sample)
    return {
        "mode": name,
        "events": int(err.size),
        "error_p50": pct(err, 50),
        "error_p99": pct(err, 99),
        "error_max": float(np.max(err)),
        "error_min": float(np.min(err)),
        "omega_p50": pct(om, 50),
        "omega_mean": float(np.mean(om)),
        "blur_p50": pct(blur, 50),
        "blur_p99": pct(blur, 99),
        "blur_max": float(np.max(blur)),
    }


def write_summary(path, label, stats, platform_note):
    lines = [
        f"label: {label}",
        f"platform_note: {platform_note}",
        f"blur_model: blur_px ≈ (omega_at_capture - omega_min_true) * {EXPOSURE_S} * {FOCAL_PX:.4f}",
        f"exposure_s: {EXPOSURE_S}",
        f"focal_px_per_rad: {FOCAL_PX:.4f}",
        "focal_model: 4000 px across a 60 degree horizontal field of view",
        "",
        "| mode | events | error_ns p50 | error_ns p99 | error_ns max | omega p50 (rad/s) | blur_px p50 | blur_px p99 | blur_px max |",
        "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for stat in stats:
        lines.append(
            "| {mode} | {events} | {error_p50:.1f} | {error_p99:.1f} | {error_max:.1f} | "
            "{omega_p50:.5f} | {blur_p50:.3f} | {blur_p99:.3f} | {blur_max:.3f} |".format(**stat)
        )
    lines.append("")
    text = "\n".join(lines)
    path.write_text(text)
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rt", required=True)
    parser.add_argument("--naive", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--label", default="Linux posix (not QNX)")
    parser.add_argument(
        "--platform-note",
        default="Linux posix build. These numbers are not a QNX measurement.",
    )
    args = parser.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    rt = load_csv(args.rt)
    naive = load_csv(args.naive)
    stats = [row_stats("rt", rt), row_stats("naive", naive)]
    write_summary(out_dir / "summary.txt", args.label, stats, args.platform_note)

    fig = plt.figure(figsize=(9.6, 6.6))
    grid = fig.add_gridspec(2, 1, height_ratios=[3.4, 1.15])
    ax = fig.add_subplot(grid[0])
    lo = min(float(np.min(rt["error_us"])), float(np.min(naive["error_us"])), 0.0)
    # Keep the body of the distribution on scale. The table below carries the max,
    # which a single late poll can push several milliseconds out.
    hi = max(pct(rt["error_us"], 99.5), pct(naive["error_us"], 99.5), 50.0) * 1.15
    bins = np.linspace(lo, hi, 48)
    ax.hist(naive["error_us"], bins=bins, alpha=0.55, label="naive: usleep poll", color="#e07a3d")
    ax.hist(rt["error_us"], bins=bins, alpha=0.85, label="rt: absolute wait, SCHED_FIFO 63", color="#1f4e79")
    ax.axvline(stats[0]["error_p50"] / 1000.0, color="#1f4e79", linestyle="--", linewidth=1)
    ax.axvline(stats[1]["error_p50"] / 1000.0, color="#e07a3d", linestyle="--", linewidth=1)
    ax.set_xlim(lo, hi)
    ax.set_xlabel("timing error (microseconds), t_actual - t_target, positive means late")
    ax.set_ylabel("captures")
    ax.set_title(f"Trigger timing error\n{args.label}  (axis through the body; max is in the table)")
    ax.legend(frameon=False, loc="upper right")
    table_ax = fig.add_subplot(grid[1])
    table_ax.axis("off")
    cell = [["mode", "events", "p50 (µs)", "p99 (µs)", "max (µs)"]]
    for stat in stats:
        cell.append(
            [
                stat["mode"],
                str(stat["events"]),
                f"{stat['error_p50'] / 1000.0:.1f}",
                f"{stat['error_p99'] / 1000.0:.1f}",
                f"{stat['error_max'] / 1000.0:.1f}",
            ]
        )
    tbl = table_ax.table(cellText=cell[1:], colLabels=cell[0], loc="center", cellLoc="center")
    tbl.auto_set_font_size(False)
    tbl.set_fontsize(10)
    tbl.scale(1, 1.4)
    fig.tight_layout()
    fig.savefig(out_dir / "error_hist.png", dpi=140)
    plt.close(fig)

    fig = plt.figure(figsize=(9.6, 6.6))
    grid = fig.add_gridspec(2, 1, height_ratios=[3.4, 1.15])
    ax = fig.add_subplot(grid[0])
    ax.hist(naive["omega"], bins=40, alpha=0.55, label="naive ω at capture", color="#e07a3d")
    ax.hist(rt["omega"], bins=40, alpha=0.85, label="rt ω at capture", color="#1f4e79")
    ax.axvline(0.0, color="#222222", linewidth=1.2, label="true minimum of the clean wobble")
    omega_hi = max(pct(rt["omega"], 99.5), pct(naive["omega"], 99.5), 0.02) * 1.25
    ax.set_xlim(0.0, omega_hi)
    ax.set_xlabel("angular rate at capture (rad/s)")
    ax.set_ylabel("captures")
    ax.set_title(
        "Angular rate at the trigger versus the true still moment\n"
        f"estimate: blur_px ≈ ω_err · {EXPOSURE_S * 1000:.0f} ms · {FOCAL_PX:.0f} px/rad"
        f"   ({args.label})"
    )
    ax.legend(frameon=False, loc="upper right")
    table_ax = fig.add_subplot(grid[1])
    table_ax.axis("off")
    blur_cells = [["mode", "ω p50 (rad/s)", "blur p50 (px)", "blur p99 (px)", "blur max (px)"]]
    for stat in stats:
        blur_cells.append(
            [
                stat["mode"],
                f"{stat['omega_p50']:.4f}",
                f"{stat['blur_p50']:.2f}",
                f"{stat['blur_p99']:.2f}",
                f"{stat['blur_max']:.2f}",
            ]
        )
    tbl = table_ax.table(
        cellText=blur_cells[1:], colLabels=blur_cells[0], loc="center", cellLoc="center"
    )
    tbl.auto_set_font_size(False)
    tbl.set_fontsize(10)
    tbl.scale(1, 1.4)
    fig.tight_layout()
    fig.savefig(out_dir / "omega_compare.png", dpi=140)
    plt.close(fig)


if __name__ == "__main__":
    main()
