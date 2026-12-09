#include "trigger_naive.h"

#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

struct trigger_naive {
    trigger_args_t args;
    pthread_t thread;
};

static void *trigger_naive_thread(void *arg)
{
    trigger_args_t *args = arg;
    predictor_t pred;

    predictor_init(&pred, &args->pred);
#if defined(__QNX__) || defined(__linux__)
    (void)pthread_setname_np(pthread_self(), "trigger_naive");
#endif

    while (port_now_ns() < args->t_end_ns) {
        flight_sample_t sample;
        uint64_t t_target = 0;
        uint64_t now;

        flight_read(args->sim, &sample);
        if (predictor_step(&pred, &sample, &t_target)) {
            if (t_target > args->t_end_ns) {
                break;
            }
            /*
             * Baseline wait: poll. Each usleep(1000) is one 1 ms tick, the
             * same period as the RT timer, and the shot is taken on the
             * first wake at or after t_target. That leaves up to a poll
             * period of timing error before the scheduler adds any more.
             * This is not an absolute sleep and it does not pass the
             * remaining time to usleep (on Linux that collapses to the
             * same hrtimer as clock_nanosleep).
             */
            now = port_now_ns();
            while (now < t_target && now < args->t_end_ns) {
                usleep(1000);
                now = port_now_ns();
            }
            capture_fire(args->cap, args->plant, t_target);
        } else {
            usleep(1000);
        }
    }
    return NULL;
}

int trigger_naive_start(trigger_naive_t **out, const trigger_args_t *args)
{
    trigger_naive_t *trig = calloc(1, sizeof *trig);

    if (!trig) {
        return -1;
    }
    trig->args = *args;
    if (port_thread_create(&trig->thread, trigger_naive_thread, &trig->args,
                           PORT_SCHED_NORMAL, NULL) != 0) {
        perror("trigger_naive thread");
        free(trig);
        return -1;
    }
    fprintf(stderr, "trigger_naive sched=SCHED_OTHER usleep_poll\n");
    *out = trig;
    return 0;
}

void trigger_naive_join(trigger_naive_t *trig)
{
    if (!trig) {
        return;
    }
    pthread_join(trig->thread, NULL);
    free(trig);
}
