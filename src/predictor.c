#include "predictor.h"

#include <string.h>

void predictor_init(predictor_t *pred, const predictor_cfg_t *cfg)
{
    memset(pred, 0, sizeof *pred);
    pred->cfg = *cfg;
}

int predictor_step(predictor_t *pred, const flight_sample_t *sample,
                   uint64_t *t_target_ns)
{
    double alpha = pred->cfg.ema_alpha;
    double dt = 0.001;
    double t_to;
    int fire = 0;

    if (sample->t_ns == 0 || sample->t_ns == pred->last_t_ns) {
        return 0;
    }
    if (pred->last_t_ns != 0 && sample->t_ns > pred->last_t_ns) {
        dt = (double)(sample->t_ns - pred->last_t_ns) * 1e-9;
        if (dt < 0.0002) {
            dt = 0.0002;
        } else if (dt > 0.005) {
            dt = 0.005;
        }
    }
    pred->last_t_ns = sample->t_ns;
    pred->samples++;

    if (!pred->init) {
        pred->ema_w = sample->omega;
        pred->ema_dw = sample->domega;
        pred->init = 1;
        return 0;
    }

    pred->ema_w = (1.0 - alpha) * pred->ema_w + alpha * sample->omega;
    pred->ema_dw = (1.0 - alpha) * pred->ema_dw + alpha * sample->domega;

    if (!pred->armed) {
        if (pred->ema_w > pred->cfg.rearm) {
            pred->armed = 1;
        }
        return 0;
    }
    /* Let the smoother fill before the first commit. */
    if (pred->samples < 10) {
        return 0;
    }

    if (pred->ema_w < pred->cfg.threshold && pred->ema_dw < -pred->cfg.min_slope) {
        /*
         * Linear zero of the smoothed rate. The EMA delays the valley by
         * (1-alpha)/alpha samples; subtract that group delay so both modes
         * aim at the still moment rather than at the lagged estimate.
         */
        double lag = dt * (1.0 - alpha) / alpha;
        t_to = -pred->ema_w / pred->ema_dw - lag;
        if (t_to <= pred->cfg.horizon_s && t_to >= -0.0005) {
            fire = 1;
        }
    } else if (pred->ema_w < pred->cfg.threshold * 0.25 && pred->ema_dw >= 0.0) {
        /* The valley has already turned upward and we are still near the floor. */
        t_to = 0.0;
        fire = 1;
    }

    if (!fire) {
        return 0;
    }
    if (t_to < 0.0) {
        t_to = 0.0;
    }
    *t_target_ns = sample->t_ns + (uint64_t)(t_to * 1e9);
    pred->armed = 0;
    return 1;
}
