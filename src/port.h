#ifndef BLURTRIGGER_PORT_H
#define BLURTRIGGER_PORT_H

/*
 * Thin portability layer.
 *
 * QNX (__QNX__): timer pulses on a channel, MsgReceivePulse, ClockCycles,
 * SchedSet, SCHED_FIFO.
 * Linux posix: timerfd and clock_gettime. SCHED_FIFO is requested the same
 * way and falls back to SCHED_OTHER when the kernel refuses it.
 */

#include <pthread.h>
#include <stdint.h>
#include <time.h>

#define PORT_SCHED_RT 1       /* SCHED_FIFO at BT_RT_PRIORITY */
#define PORT_SCHED_PLANT 2    /* SCHED_FIFO at BT_PLANT_PRIORITY, else OTHER */
#define PORT_SCHED_NORMAL 3   /* SCHED_OTHER (QNX priority 10) */

typedef struct port_timer port_timer_t;

/*
 * pulse_prio: on QNX the 1 kHz tick is a pulse, and a thread that receives a
 * pulse runs at the pulse's priority. Pass the receiving thread's priority.
 * Ignored by the posix port.
 */
int port_timer_create(port_timer_t **out, long period_ns, int pulse_prio);
int port_timer_wait(port_timer_t *timer);
void port_timer_drain(port_timer_t *timer);
/*
 * Block until absolute CLOCK_MONOTONIC time t_ns.
 * QNX: one-shot high-resolution timer (TIMER_TOLERANCE of 1 ns set at
 * create, then armed with TIMER_ABSTIME), so the expiry is not rounded up
 * to the next 1 ms system tick the way clock_nanosleep is.
 * posix: clock_nanosleep(TIMER_ABSTIME).
 * Returns 0 on success, else an errno value.
 */
int port_sleep_until_ns(port_timer_t *timer, uint64_t t_ns);
void port_timer_destroy(port_timer_t *timer);

/* Monotonic nanoseconds. On QNX this is ClockCycles calibrated to CLOCK_MONOTONIC. */
uint64_t port_now_ns(void);
void port_ns_to_timespec(uint64_t ns, struct timespec *ts);

/*
 * Create a thread.
 * Returns 0 on success.
 * *rt_applied is set to 1 when a SCHED_FIFO request was accepted, else 0.
 * rt_applied may be NULL.
 */
int port_thread_create(pthread_t *thread, void *(*fn)(void *), void *arg,
                       int sched_class, int *rt_applied);

/* Called from inside the new thread as well, so SchedSet is on the RT path. */
int port_raise_fifo(int priority);

const char *port_shm_name(void);
const char *port_shm_path(void);

#endif
