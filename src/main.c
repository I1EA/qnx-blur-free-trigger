#include "capture.h"
#include "common.h"
#include "flight_sim.h"
#include "load_gen.h"
#include "port.h"
#include "trigger_naive.h"
#include "trigger_rt.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void usage(const char *argv0)
{
    fprintf(stderr,
            "Usage: %s --mode rt|naive --duration SEC --load N --out FILE [--churn]\n"
            "          [--amp RAD_S] [--freq HZ] [--noise SIGMA] [--dw-noise SIGMA]\n"
            "          [--seed N]\n"
            "\n"
            "Fires a virtual camera at the angular-rate minimum of a simulated\n"
            "micro-drone wobble. rt uses a 1 kHz timer and an absolute wait\n"
            "(QNX high-resolution timer, posix clock_nanosleep) at SCHED_FIFO 63.\n"
            "naive uses the same shot decision\n"
            "with usleep polling at SCHED_OTHER.\n",
            argv0);
}

static int parse_u64(const char *text, uint64_t *out)
{
    char *end = NULL;
    unsigned long long v;

    errno = 0;
    v = strtoull(text, &end, 10);
    if (errno || end == text || *end != '\0') {
        return -1;
    }
    *out = (uint64_t)v;
    return 0;
}

static int parse_f64(const char *text, double *out)
{
    char *end = NULL;
    double v;

    errno = 0;
    v = strtod(text, &end);
    if (errno || end == text || *end != '\0') {
        return -1;
    }
    *out = v;
    return 0;
}

static int parse_i(const char *text, int *out)
{
    char *end = NULL;
    long v;

    errno = 0;
    v = strtol(text, &end, 10);
    if (errno || end == text || *end != '\0') {
        return -1;
    }
    *out = (int)v;
    return 0;
}

static void sleep_until(uint64_t t_end_ns)
{
    struct timespec ts;
    int rc;

    port_ns_to_timespec(t_end_ns, &ts);
    do {
        rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    } while (rc == EINTR);
}

int main(int argc, char **argv)
{
    flight_config_t plant;
    predictor_cfg_t pred;
    const char *mode = NULL;
    const char *out_path = NULL;
    double duration_s = 60.0;
    int load_n = 0;
    int churn = 0;
    int i;
    flight_sim_t *sim = NULL;
    capture_t cap;
    load_gen_t *load = NULL;
    trigger_args_t args;
    uint64_t t_end;
    int rc = 1;

    memset(&plant, 0, sizeof plant);
    plant.amp = BT_DEFAULT_AMP;
    plant.freq = BT_DEFAULT_FREQ;
    plant.noise = BT_DEFAULT_NOISE;
    plant.dw_noise = BT_DEFAULT_DW_NOISE;
    plant.seed = BT_DEFAULT_SEED;

    memset(&pred, 0, sizeof pred);
    pred.threshold = BT_DEFAULT_THRESHOLD;
    pred.rearm = BT_DEFAULT_REARM;
    pred.min_slope = BT_DEFAULT_MIN_SLOPE;
    pred.horizon_s = BT_DEFAULT_HORIZON_S;
    pred.ema_alpha = BT_DEFAULT_EMA_ALPHA;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(argv[0]);
            return 0;
        }
        if (strcmp(a, "--churn") == 0) {
            churn = 1;
            continue;
        }
        if (i + 1 >= argc) {
            usage(argv[0]);
            return 1;
        }
        if (strcmp(a, "--mode") == 0) {
            mode = argv[++i];
        } else if (strcmp(a, "--duration") == 0) {
            if (parse_f64(argv[++i], &duration_s) != 0) {
                fprintf(stderr, "bad --duration\n");
                return 1;
            }
        } else if (strcmp(a, "--load") == 0) {
            if (parse_i(argv[++i], &load_n) != 0) {
                fprintf(stderr, "bad --load\n");
                return 1;
            }
        } else if (strcmp(a, "--out") == 0) {
            out_path = argv[++i];
        } else if (strcmp(a, "--amp") == 0) {
            if (parse_f64(argv[++i], &plant.amp) != 0) {
                return 1;
            }
        } else if (strcmp(a, "--freq") == 0) {
            if (parse_f64(argv[++i], &plant.freq) != 0) {
                return 1;
            }
        } else if (strcmp(a, "--noise") == 0) {
            if (parse_f64(argv[++i], &plant.noise) != 0) {
                return 1;
            }
        } else if (strcmp(a, "--dw-noise") == 0) {
            if (parse_f64(argv[++i], &plant.dw_noise) != 0) {
                return 1;
            }
        } else if (strcmp(a, "--seed") == 0) {
            if (parse_u64(argv[++i], &plant.seed) != 0) {
                return 1;
            }
        } else {
            fprintf(stderr, "unknown argument %s\n", a);
            usage(argv[0]);
            return 1;
        }
    }

    if (!mode || (strcmp(mode, "rt") != 0 && strcmp(mode, "naive") != 0)) {
        fprintf(stderr, "--mode rt|naive is required\n");
        usage(argv[0]);
        return 1;
    }
    if (!out_path) {
        fprintf(stderr, "--out is required\n");
        usage(argv[0]);
        return 1;
    }
    if (!(duration_s > 0.0) || load_n < 0) {
        fprintf(stderr, "duration must be positive and load must be >= 0\n");
        return 1;
    }
    if (flight_config_check(&plant) != 0) {
        return 1;
    }

    fprintf(stderr,
            "blurtrigger mode=%s duration=%.3fs load=%d churn=%d seed=%" PRIu64 "\n"
            "plant A=%.3f rad/s f=%.3f Hz noise=%.4f dw_noise=%.3f\n",
            mode, duration_s, load_n, churn, plant.seed, plant.amp, plant.freq,
            plant.noise, plant.dw_noise);

    if (capture_open(&cap, out_path, mode) != 0) {
        return 1;
    }
    if (flight_sim_start(&sim, &plant) != 0) {
        capture_close(&cap);
        return 1;
    }
    /* Let the plant publish at least one sample before the trigger starts. */
    {
        struct timespec ts;
        uint64_t warm = port_now_ns() + 20000000ULL;
        port_ns_to_timespec(warm, &ts);
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    }
    if (load_gen_start(&load, load_n, churn) != 0) {
        flight_sim_request_stop(sim);
        flight_sim_join(sim);
        capture_close(&cap);
        return 1;
    }

    memset(&args, 0, sizeof args);
    args.sim = sim;
    args.plant = &plant;
    args.cap = &cap;
    args.t_end_ns = port_now_ns() + (uint64_t)(duration_s * 1e9);
    args.pred = pred;
    t_end = args.t_end_ns;

    if (strcmp(mode, "rt") == 0) {
        trigger_rt_t *trig = NULL;
        if (trigger_rt_start(&trig, &args) == 0) {
            sleep_until(t_end);
            trigger_rt_join(trig);
            rc = 0;
        }
    } else {
        trigger_naive_t *trig = NULL;
        if (trigger_naive_start(&trig, &args) == 0) {
            sleep_until(t_end);
            trigger_naive_join(trig);
            rc = 0;
        }
    }

    flight_sim_request_stop(sim);
    flight_sim_join(sim);
    load_gen_stop(load);
    if (rc == 0) {
        capture_summary(&cap);
    }
    capture_close(&cap);
    return rc;
}
