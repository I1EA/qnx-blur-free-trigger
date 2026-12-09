#include "flight_sim.h"

#include "common.h"
#include "port.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Published state is a seqlock. The sequence is odd while a write is in
 * progress. Payloads are atomics so the C memory model has no data race;
 * the sequence tells the reader whether the fields belong to one update.
 */
typedef struct {
    _Atomic uint32_t seq;
    _Atomic uint64_t t_ns;
    _Atomic uint64_t omega_bits;
    _Atomic uint64_t domega_bits;
} flight_pub_t;

struct flight_sim {
    flight_config_t cfg;
    flight_pub_t pub;
    port_timer_t *timer;
    pthread_t thread;
    _Atomic int stop;
    uint64_t rng;
};

static uint64_t rng_u64(uint64_t *state)
{
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static double rng_uniform_open(uint64_t *state)
{
    double u = (double)(rng_u64(state) >> 11) * (1.0 / 9007199254740992.0);
    if (u < 1e-12) {
        u = 1e-12;
    }
    return u;
}

static double rng_gauss(uint64_t *state)
{
    double u1 = rng_uniform_open(state);
    double u2 = rng_uniform_open(state);
    return sqrt(-2.0 * log(u1)) * cos(2.0 * BT_PI * u2);
}

static uint64_t double_to_bits(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    return bits;
}

static double bits_to_double(uint64_t bits)
{
    double x;
    memcpy(&x, &bits, sizeof x);
    return x;
}

static double seconds_of(uint64_t t_ns)
{
    return (double)t_ns * 1e-9;
}

double flight_omega_clean(const flight_config_t *cfg, uint64_t t_ns)
{
    double theta = 2.0 * BT_PI * cfg->freq * seconds_of(t_ns);
    return cfg->amp * fabs(sin(theta));
}

double flight_domega_clean(const flight_config_t *cfg, uint64_t t_ns)
{
    double theta = 2.0 * BT_PI * cfg->freq * seconds_of(t_ns);
    double s = sin(theta);
    double sgn = (double)((s > 0.0) - (s < 0.0));
    return cfg->amp * sgn * cos(theta) * (2.0 * BT_PI * cfg->freq);
}

uint64_t flight_nearest_min_ns(const flight_config_t *cfg, uint64_t t_ns)
{
    double half = 0.5 / cfg->freq;
    double t = seconds_of(t_ns);
    double k = round(t / half);
    double t_min = k * half;
    if (t_min < 0.0) {
        t_min = 0.0;
    }
    return (uint64_t)(t_min * 1e9);
}

int flight_config_check(const flight_config_t *cfg)
{
    int k;

    if (!(cfg->amp > 0.0) || !(cfg->freq > 0.0)) {
        fprintf(stderr, "flight_sim: amplitude and frequency must be positive\n");
        return -1;
    }
    for (k = 1; k <= 4; k++) {
        double half = 0.5 / cfg->freq;
        uint64_t t_min = (uint64_t)(k * half * 1e9);
        double w = flight_omega_clean(cfg, t_min);
        double before = flight_domega_clean(cfg, t_min - 1000000ULL);
        double after = flight_domega_clean(cfg, t_min + 1000000ULL);
        if (fabs(w) > 1e-6 || !(before < 0.0) || !(after > 0.0)) {
            fprintf(stderr, "flight_sim: analytic wobble failed its self-check\n");
            return -1;
        }
    }
    return 0;
}

static void publish(flight_pub_t *pub, uint64_t t_ns, double omega, double domega)
{
    uint32_t seq = atomic_load_explicit(&pub->seq, memory_order_relaxed);

    atomic_store_explicit(&pub->seq, seq + 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&pub->t_ns, t_ns, memory_order_relaxed);
    atomic_store_explicit(&pub->omega_bits, double_to_bits(omega), memory_order_relaxed);
    atomic_store_explicit(&pub->domega_bits, double_to_bits(domega), memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&pub->seq, seq + 2u, memory_order_release);
}

void flight_read(const flight_sim_t *sim, flight_sample_t *sample)
{
    const flight_pub_t *pub = &sim->pub;

    for (;;) {
        uint32_t s1 = atomic_load_explicit(&pub->seq, memory_order_acquire);
        uint64_t t_ns;
        uint64_t omega_bits;
        uint64_t domega_bits;
        uint32_t s2;

        if (s1 & 1u) {
            continue;
        }
        t_ns = atomic_load_explicit(&pub->t_ns, memory_order_relaxed);
        omega_bits = atomic_load_explicit(&pub->omega_bits, memory_order_relaxed);
        domega_bits = atomic_load_explicit(&pub->domega_bits, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        s2 = atomic_load_explicit(&pub->seq, memory_order_acquire);
        if (s1 == s2 && (s2 & 1u) == 0u) {
            sample->t_ns = t_ns;
            sample->omega = bits_to_double(omega_bits);
            sample->domega = bits_to_double(domega_bits);
            return;
        }
    }
}

static void flight_step(flight_sim_t *sim)
{
    uint64_t t_ns = port_now_ns();
    double omega = flight_omega_clean(&sim->cfg, t_ns);
    double domega = flight_domega_clean(&sim->cfg, t_ns);

    if (sim->cfg.noise > 0.0) {
        omega += sim->cfg.noise * rng_gauss(&sim->rng);
    }
    /*
     * A one-sample difference of the rate noise is tens of rad/s^2 and
     * hides the valley. Publish the clean acceleration plus a modest
     * noise term, which is what a short filtered gyro derivative looks like.
     */
    if (sim->cfg.dw_noise > 0.0) {
        domega += sim->cfg.dw_noise * rng_gauss(&sim->rng);
    }
    publish(&sim->pub, t_ns, omega, domega);
}

static void *flight_thread(void *arg)
{
    flight_sim_t *sim = arg;

#if defined(__QNX__) || defined(__linux__)
    (void)pthread_setname_np(pthread_self(), "flight_sim");
#endif
    (void)port_raise_fifo(BT_PLANT_PRIORITY);

    while (atomic_load_explicit(&sim->stop, memory_order_acquire) == 0) {
        if (port_timer_wait(sim->timer) != 0) {
            break;
        }
        if (atomic_load_explicit(&sim->stop, memory_order_acquire) != 0) {
            break;
        }
        flight_step(sim);
    }
    return NULL;
}

int flight_sim_start(flight_sim_t **out, const flight_config_t *cfg)
{
    flight_sim_t *sim = calloc(1, sizeof *sim);
    int rt_applied = 0;

    if (!sim) {
        return -1;
    }
    sim->cfg = *cfg;
    sim->rng = cfg->seed ? cfg->seed : 0x9E3779B97F4A7C15ULL;
    atomic_store(&sim->stop, 0);
    if (port_timer_create(&sim->timer, BT_PERIOD_NS, BT_PLANT_PRIORITY) != 0) {
        perror("flight_sim timer");
        free(sim);
        return -1;
    }
    if (port_thread_create(&sim->thread, flight_thread, sim, PORT_SCHED_PLANT,
                           &rt_applied) != 0) {
        perror("flight_sim thread");
        port_timer_destroy(sim->timer);
        free(sim);
        return -1;
    }
    fprintf(stderr, "flight_sim sched=%s\n",
            rt_applied ? "SCHED_FIFO:40" : "SCHED_OTHER (SCHED_FIFO unavailable)");
    *out = sim;
    return 0;
}

void flight_sim_request_stop(flight_sim_t *sim)
{
    atomic_store_explicit(&sim->stop, 1, memory_order_release);
}

void flight_sim_join(flight_sim_t *sim)
{
    if (!sim) {
        return;
    }
    pthread_join(sim->thread, NULL);
    port_timer_destroy(sim->timer);
    free(sim);
}
