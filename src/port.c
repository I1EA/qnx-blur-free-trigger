#include "port.h"

#include "common.h"

#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __QNX__
#include <sys/neutrino.h>
#include <sys/siginfo.h>
#include <sys/syspage.h>
#include <sys/netmgr.h>
#else
#include <poll.h>
#include <sys/timerfd.h>
#include <unistd.h>
#endif

#define PORT_PULSE_TICK 1
#define PORT_PULSE_SHOT 2

struct port_timer {
#ifdef __QNX__
    int chid;
    int coid;
    timer_t timerid;
    timer_t shotid;
#endif
#ifndef __QNX__
    int tfd;
#endif
};

#ifdef __QNX__
static uint64_t g_cycles_per_sec;
static int64_t g_mono_minus_cyc_ns;
static int g_calibrated;

static uint64_t cycles_to_ns(uint64_t cycles)
{
    uint64_t cps = g_cycles_per_sec;
    if (cps == 0) {
        return 0;
    }
    return (cycles / cps) * 1000000000ULL +
           ((cycles % cps) * 1000000000ULL) / cps;
}

static void calibrate_cycles(void)
{
    struct timespec ts;
    uint64_t mono_ns;
    uint64_t cyc_ns;

    g_cycles_per_sec = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    mono_ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    cyc_ns = cycles_to_ns(ClockCycles());
    g_mono_minus_cyc_ns = (int64_t)mono_ns - (int64_t)cyc_ns;
    g_calibrated = 1;
}
#endif

uint64_t port_now_ns(void)
{
#ifdef __QNX__
    uint64_t cyc_ns;

    if (!g_calibrated) {
        calibrate_cycles();
    }
    cyc_ns = cycles_to_ns(ClockCycles());
    return (uint64_t)((int64_t)cyc_ns + g_mono_minus_cyc_ns);
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

void port_ns_to_timespec(uint64_t ns, struct timespec *ts)
{
    ts->tv_sec = (time_t)(ns / 1000000000ULL);
    ts->tv_nsec = (long)(ns % 1000000000ULL);
}

const char *port_shm_name(void)
{
    return "/gpio_cam";
}

const char *port_shm_path(void)
{
#ifdef __QNX__
    return "/dev/shmem/gpio_cam";
#else
    return "/dev/shm/gpio_cam";
#endif
}

int port_raise_fifo(int priority)
{
    struct sched_param sp;
    int ok = 0;

    memset(&sp, 0, sizeof sp);
    sp.sched_priority = priority;

#ifdef __QNX__
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == 0) {
        ok = 1;
    }
#endif
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0) {
        ok = 1;
    }
    return ok;
}

static int fill_sched(int sched_class, int *policy, struct sched_param *sp)
{
    memset(sp, 0, sizeof *sp);
    if (sched_class == PORT_SCHED_RT) {
        *policy = SCHED_FIFO;
        sp->sched_priority = BT_RT_PRIORITY;
        return 1;
    }
    if (sched_class == PORT_SCHED_PLANT) {
        *policy = SCHED_FIFO;
        sp->sched_priority = BT_PLANT_PRIORITY;
        return 1;
    }
#ifdef __QNX__
    /*
     * QNX SCHED_OTHER is the non-realtime policy (implemented as round-robin).
     * Priority 0 is the idle thread, so normal work runs at priority 10.
     */
    *policy = SCHED_OTHER;
    sp->sched_priority = 10;
#else
    *policy = SCHED_OTHER;
    sp->sched_priority = 0;
#endif
    return 0;
}

int port_thread_create(pthread_t *thread, void *(*fn)(void *), void *arg,
                       int sched_class, int *rt_applied)
{
    pthread_attr_t attr;
    struct sched_param sp;
    int policy = SCHED_OTHER;
    int want_rt;
    int rc;

    want_rt = fill_sched(sched_class, &policy, &sp);
    if (rt_applied) {
        *rt_applied = 0;
    }

    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, policy);
    pthread_attr_setschedparam(&attr, &sp);

    rc = pthread_create(thread, &attr, fn, arg);
    pthread_attr_destroy(&attr);
    if (rc == 0) {
        if (rt_applied) {
            *rt_applied = want_rt ? 1 : 0;
        }
        return 0;
    }
    if (!want_rt || rc != EPERM) {
        errno = rc;
        return -1;
    }

    rc = pthread_create(thread, NULL, fn, arg);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    if (rt_applied) {
        *rt_applied = 0;
    }
    return 0;
}

int port_timer_create(port_timer_t **out, long period_ns, int pulse_prio)
{
    port_timer_t *timer;
    struct itimerspec its;

    timer = calloc(1, sizeof *timer);
    if (!timer) {
        return -1;
    }

#ifndef __QNX__
    (void)pulse_prio;
#endif
    memset(&its, 0, sizeof its);
    its.it_value.tv_nsec = period_ns;
    its.it_interval.tv_nsec = period_ns;

#ifdef __QNX__
    {
        struct sigevent event;

        timer->chid = ChannelCreate(_NTO_CHF_PRIVATE);
        if (timer->chid == -1) {
            free(timer);
            return -1;
        }
        timer->coid = ConnectAttach(ND_LOCAL_NODE, 0, timer->chid,
                                     _NTO_SIDE_CHANNEL, 0);
        if (timer->coid == -1) {
            ChannelDestroy(timer->chid);
            free(timer);
            return -1;
        }
        SIGEV_PULSE_INIT(&event, timer->coid, pulse_prio,
                         PORT_PULSE_TICK, 0);
        if (timer_create(CLOCK_MONOTONIC, &event, &timer->timerid) == -1) {
            ConnectDetach(timer->coid);
            ChannelDestroy(timer->chid);
            free(timer);
            return -1;
        }
        if (timer_settime(timer->timerid, 0, &its, NULL) == -1) {
            timer_delete(timer->timerid);
            ConnectDetach(timer->coid);
            ChannelDestroy(timer->chid);
            free(timer);
            return -1;
        }
        SIGEV_PULSE_INIT(&event, timer->coid, pulse_prio, PORT_PULSE_SHOT, 0);
        if (timer_create(CLOCK_MONOTONIC, &event, &timer->shotid) == -1) {
            timer_delete(timer->timerid);
            ConnectDetach(timer->coid);
            ChannelDestroy(timer->chid);
            free(timer);
            return -1;
        }
        /*
         * High-resolution timer: a tolerance below the tick, set before the
         * timer is armed, makes the kernel program the timer hardware for
         * the exact expiry instead of the next 1 ms tick. Needs the
         * PROCMGR_AID_HIGH_RESOLUTION_TIMER ability (root has it).
         */
        {
            struct itimerspec tol;

            memset(&tol, 0, sizeof tol);
            tol.it_value.tv_nsec = 1;
            if (timer_settime(timer->shotid, TIMER_TOLERANCE, &tol, NULL) == -1) {
                perror("timer_settime TIMER_TOLERANCE (high-resolution timer)");
            }
        }
    }
#else
    timer->tfd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
    if (timer->tfd == -1) {
        free(timer);
        return -1;
    }
    if (timerfd_settime(timer->tfd, 0, &its, NULL) == -1) {
        close(timer->tfd);
        free(timer);
        return -1;
    }
#endif

    *out = timer;
    return 0;
}

int port_timer_wait(port_timer_t *timer)
{
#ifdef __QNX__
    struct _pulse pulse;

    for (;;) {
        if (MsgReceivePulse(timer->chid, &pulse, sizeof pulse, NULL) == -1) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (pulse.code == PORT_PULSE_TICK) {
            return 0;
        }
    }
#else
    for (;;) {
        uint64_t expirations = 0;
        ssize_t n = read(timer->tfd, &expirations, sizeof expirations);
        if (n == (ssize_t)sizeof expirations) {
            return 0;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return -1;
    }
#endif
}

void port_timer_drain(port_timer_t *timer)
{
#ifdef __QNX__
    /*
     * Pull queued tick pulses without blocking, so a burst that arrived
     * during clock_nanosleep does not step the predictor several times
     * on stale wakes. TimerTimeout arms a one-shot receive timeout.
     */
    for (;;) {
        struct _pulse pulse;
        uint64_t ntime = 1;

        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, NULL, &ntime, NULL);
        if (MsgReceivePulse(timer->chid, &pulse, sizeof pulse, NULL) == -1) {
            break;
        }
    }
#else
    struct pollfd pfd;

    pfd.fd = timer->tfd;
    pfd.events = POLLIN;
    while (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
        uint64_t expirations = 0;
        ssize_t n = read(timer->tfd, &expirations, sizeof expirations);
        if (n < 0) {
            break;
        }
    }
#endif
}

int port_sleep_until_ns(port_timer_t *timer, uint64_t t_ns)
{
#ifdef __QNX__
    struct itimerspec its;
    struct _pulse pulse;

    memset(&its, 0, sizeof its);
    port_ns_to_timespec(t_ns, &its.it_value);
    if (timer_settime(timer->shotid, TIMER_ABSTIME, &its, NULL) == -1) {
        return errno;
    }
    /* Tick pulses that arrive meanwhile are dropped; the caller drains anyway. */
    for (;;) {
        if (MsgReceivePulse(timer->chid, &pulse, sizeof pulse, NULL) == -1) {
            if (errno == EINTR) {
                continue;
            }
            return errno;
        }
        if (pulse.code == PORT_PULSE_SHOT) {
            return 0;
        }
    }
#else
    struct timespec ts;
    int rc;

    (void)timer;
    port_ns_to_timespec(t_ns, &ts);
    do {
        rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    } while (rc == EINTR);
    return rc;
#endif
}

void port_timer_destroy(port_timer_t *timer)
{
    if (!timer) {
        return;
    }
#ifdef __QNX__
    timer_delete(timer->shotid);
    timer_delete(timer->timerid);
    ConnectDetach(timer->coid);
    ChannelDestroy(timer->chid);
#else
    close(timer->tfd);
#endif
    free(timer);
}
