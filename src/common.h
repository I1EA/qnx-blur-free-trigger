#ifndef BLURTRIGGER_COMMON_H
#define BLURTRIGGER_COMMON_H

/*
 * Shared defaults for the simulated micro-drone wobble and the trigger.
 *
 * omega(t) = A * |sin(2 * pi * f * t)| + gaussian noise
 *
 * Minima of the clean signal sit at t = k / (2 f) and the clean value
 * there is 0. Both trigger modes share these numbers so the only
 * intentional difference between them is scheduling and the wait.
 */

#define BT_PI 3.14159265358979323846

#define BT_DEFAULT_AMP 4.0          /* rad/s, peak of the clean wobble */
#define BT_DEFAULT_FREQ 3.0         /* Hz of the underlying sine */
#define BT_DEFAULT_NOISE 0.01       /* rad/s, stddev of measurement noise */
#define BT_DEFAULT_DW_NOISE 0.8     /* rad/s^2, stddev on published d(omega)/dt */
#define BT_DEFAULT_SEED 1ULL

#define BT_DEFAULT_THRESHOLD 0.9    /* rad/s, valley window */
#define BT_DEFAULT_REARM 1.6        /* rad/s, must climb this high before the next shot */
#define BT_DEFAULT_MIN_SLOPE 8.0    /* rad/s^2, minimum descent to trust a prediction */
#define BT_DEFAULT_HORIZON_S 0.004  /* s, lock t_target inside this short horizon */
#define BT_DEFAULT_EMA_ALPHA 0.35

#define BT_PERIOD_NS 1000000L       /* 1 ms plant and RT decision period */
#define BT_RT_PRIORITY 63
#define BT_PLANT_PRIORITY 40

/* First-order blur estimate used by scripts/plot_jitter.py.
 * blur_px ≈ (omega_at_capture - omega_min_true) * exposure_s * focal_px_per_rad
 * 4000 px across a 60 degree (pi/3 rad) horizontal field of view.
 */
#define BT_BLUR_EXPOSURE_S 0.008
#define BT_BLUR_SENSOR_PX 4000.0
#define BT_BLUR_HFOV_RAD (BT_PI / 3.0)

#endif
