#ifndef BLURTRIGGER_PREDICTOR_H
#define BLURTRIGGER_PREDICTOR_H

/*
 * Shared shot decision for the realtime path and the usleep baseline.
 * The aim point is the next angular-rate minimum. Scheduling is not
 * decided here.
 */

#include "flight_sim.h"

typedef struct {
    double threshold;
    double rearm;
    double min_slope;
    double horizon_s;
    double ema_alpha;
} predictor_cfg_t;

typedef struct {
    predictor_cfg_t cfg;
    double ema_w;
    double ema_dw;
    uint64_t last_t_ns;
    unsigned samples;
    int init;
    int armed;
} predictor_t;

void predictor_init(predictor_t *pred, const predictor_cfg_t *cfg);

/* Returns 1 and writes t_target_ns when a shot should be committed. */
int predictor_step(predictor_t *pred, const flight_sample_t *sample,
                   uint64_t *t_target_ns);

#endif
