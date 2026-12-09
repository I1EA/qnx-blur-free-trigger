#ifndef BLURTRIGGER_FLIGHT_SIM_H
#define BLURTRIGGER_FLIGHT_SIM_H

/*
 * Module A. A 1 ms timer evaluates a simulated body rate and publishes it
 * through a seqlock. The trigger tasks only read this snapshot.
 */

#include <stdint.h>

typedef struct {
    double amp;
    double freq;
    double noise;
    double dw_noise;
    uint64_t seed;
} flight_config_t;

typedef struct {
    uint64_t t_ns;
    double omega;
    double domega;
} flight_sample_t;

typedef struct flight_sim flight_sim_t;

int flight_config_check(const flight_config_t *cfg);
int flight_sim_start(flight_sim_t **out, const flight_config_t *cfg);
void flight_sim_request_stop(flight_sim_t *sim);
void flight_sim_join(flight_sim_t *sim);
void flight_read(const flight_sim_t *sim, flight_sample_t *sample);

double flight_omega_clean(const flight_config_t *cfg, uint64_t t_ns);
double flight_domega_clean(const flight_config_t *cfg, uint64_t t_ns);
uint64_t flight_nearest_min_ns(const flight_config_t *cfg, uint64_t t_ns);

#endif
