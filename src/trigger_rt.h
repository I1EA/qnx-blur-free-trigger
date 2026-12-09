#ifndef BLURTRIGGER_TRIGGER_RT_H
#define BLURTRIGGER_TRIGGER_RT_H

#include "capture.h"
#include "predictor.h"

#include <pthread.h>
#include <stdint.h>

typedef struct {
    flight_sim_t *sim;
    const flight_config_t *plant;
    capture_t *cap;
    uint64_t t_end_ns;
    predictor_cfg_t pred;
    int *rt_applied;
} trigger_args_t;

typedef struct trigger_rt trigger_rt_t;

int trigger_rt_start(trigger_rt_t **out, const trigger_args_t *args);
void trigger_rt_join(trigger_rt_t *trig);

#endif
