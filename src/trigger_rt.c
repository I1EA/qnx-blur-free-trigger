#include "trigger_rt.h"

#include "common.h"
#include "port.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef __QNX__
#include <sys/prctl.h>
#endif

struct trigger_rt {
    trigger_args_t args;
    pthread_t thread;
};

static void *trigger_rt_thread(void *arg)
{
    trigger_args_t *args = arg;
    port_timer_t *timer = NULL;
    predictor_t pred;
    int fifo_ok;

    predictor_init(&pred, &args->pred);
#if defined(__QNX__) || defined(__linux__)
    (void)pthread_setname_np(pthread_self(), "trigger_rt");
#endif

    /*
     * Ask again from this thread. pthread_attr_setschedparam on create is
     * the first attempt; SchedSet covers the QNX API by name.
     */
    fifo_ok = port_raise_fifo(BT_RT_PRIORITY);
    (void)fifo_ok;
#ifndef __QNX__
    /*
     * Linux coalesces timers by the thread's timer slack (default 50 us)
     * unless the thread is realtime. SCHED_FIFO clears that on a host that
     * allows it. When it does not, drop slack to 1 ns so the absolute sleep
     * is actually absolute. QNX has no timer slack; this call is posix-only.
     */
    if (prctl(PR_SET_TIMERSLACK, 1L, 0L, 0L, 0L) != 0) {
        perror("prctl PR_SET_TIMERSLACK");
    }
#endif

    if (port_timer_create(&timer, BT_PERIOD_NS) != 0) {
        perror("trigger_rt timer");
        return NULL;
    }

    while (port_now_ns() < args->t_end_ns) {
        flight_sample_t sample;
        uint64_t t_target = 0;
        struct timespec abs_ts;
        int rc;

        if (port_timer_wait(timer) != 0) {
            break;
        }
        if (port_now_ns() >= args->t_end_ns) {
            break;
        }
        flight_read(args->sim, &sample);
        if (!predictor_step(&pred, &sample, &t_target)) {
            continue;
        }
        if (t_target > args->t_end_ns) {
            break;
        }
        port_ns_to_timespec(t_target, &abs_ts);
        do {
            rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &abs_ts, NULL);
        } while (rc == EINTR);
        if (rc != 0) {
            fprintf(stderr, "clock_nanosleep: %s\n", strerror(rc));
        }
        capture_fire(args->cap, args->plant, t_target);
        port_timer_drain(timer);
    }

    port_timer_destroy(timer);
    return NULL;
}

int trigger_rt_start(trigger_rt_t **out, const trigger_args_t *args)
{
    trigger_rt_t *trig = calloc(1, sizeof *trig);
    int created_fifo = 0;

    if (!trig) {
        return -1;
    }
    trig->args = *args;
    trig->args.rt_applied = NULL;
    if (port_thread_create(&trig->thread, trigger_rt_thread, &trig->args,
                           PORT_SCHED_RT, &created_fifo) != 0) {
        perror("trigger_rt thread");
        free(trig);
        return -1;
    }
    fprintf(stderr, "trigger_rt sched=%s\n",
            created_fifo ? "SCHED_FIFO:63" : "SCHED_OTHER (SCHED_FIFO unavailable)");
    *out = trig;
    return 0;
}

void trigger_rt_join(trigger_rt_t *trig)
{
    if (!trig) {
        return;
    }
    pthread_join(trig->thread, NULL);
    free(trig);
}
