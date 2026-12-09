#ifndef BLURTRIGGER_CAPTURE_H
#define BLURTRIGGER_CAPTURE_H

/*
 * Module C. capture_fire() is the trigger edge: it timestamps the
 * call, toggles a shared-memory GPIO, and appends one CSV row.
 *
 * Columns:
 *   mode,t_target_ns,t_actual_ns,error_ns,omega_at_capture,omega_min_true
 *
 * omega_at_capture is the clean plant rate at t_actual (the rotation that
 * produces blur). omega_min_true is the clean rate at the nearest valley,
 * which is 0 for this |sin| wobble. Measurement noise is not motion.
 */

#include "flight_sim.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define GPIO_CAM_MAGIC 0x43414D31u /* 'CAM1' */

typedef struct {
    uint32_t magic;
    uint32_t version;
    _Atomic uint32_t seq;
    _Atomic uint32_t level;
    _Atomic uint64_t t_edge_ns;
    _Atomic uint64_t t_target_ns;
    char mode[16];
} gpio_cam_t;

typedef struct {
    FILE *fp;
    gpio_cam_t *gpio;
    int shm_fd;
    char mode[16];
    int64_t *errors;
    size_t nerrors;
    size_t errors_cap;
    double omega_sum;
} capture_t;

int capture_open(capture_t *cap, const char *csv_path, const char *mode);
void capture_fire(capture_t *cap, const flight_config_t *plant, uint64_t t_target_ns);
void capture_summary(const capture_t *cap);
void capture_close(capture_t *cap);

#endif
