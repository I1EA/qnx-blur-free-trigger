#include "load_gen.h"

#include "port.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    _Atomic int *stop;
    int churn;
    int index;
} load_arg_t;

struct load_gen {
    int nthreads;
    pthread_t *threads;
    load_arg_t *args;
    _Atomic int stop;
};

static volatile uint64_t g_load_sink;

static void *load_thread(void *arg)
{
    load_arg_t *job = arg;
    uint64_t acc = 0x1234ULL + (uint64_t)job->index;
    unsigned char *buf = NULL;
    size_t bytes = 1u << 20;
    int fd = -1;
    char name[] = "/tmp/blurtrigger-churn-XXXXXX";

#if defined(__QNX__) || defined(__linux__)
    (void)pthread_setname_np(pthread_self(), "load_gen");
#endif

    if (job->churn) {
        buf = malloc(bytes);
        if (buf) {
            memset(buf, 0xA5, bytes);
        }
        fd = mkstemp(name);
        if (fd >= 0) {
            unlink(name);
        }
    }

    while (atomic_load_explicit(job->stop, memory_order_acquire) == 0) {
        int i;
        for (i = 0; i < 20000; i++) {
            acc = acc * 1664525ULL + 1013904223ULL + (uint64_t)i;
        }
        if (buf) {
            buf[acc % bytes] ^= (unsigned char)acc;
            if (fd >= 0 && (acc & 0x3FFULL) == 0ULL) {
                if (write(fd, buf, 4096) < 0) {
                    /* The churn is best-effort. Keep the CPU load running. */
                }
            }
        }
    }

    g_load_sink = acc;
    if (fd >= 0) {
        close(fd);
    }
    free(buf);
    return NULL;
}

int load_gen_start(load_gen_t **out, int nthreads, int churn)
{
    load_gen_t *load;
    int i;

    if (nthreads <= 0) {
        *out = NULL;
        fprintf(stderr, "load_gen threads=0 churn=%d\n", churn);
        return 0;
    }
    load = calloc(1, sizeof *load);
    if (!load) {
        return -1;
    }
    load->nthreads = nthreads;
    load->threads = calloc((size_t)nthreads, sizeof *load->threads);
    load->args = calloc((size_t)nthreads, sizeof *load->args);
    if (!load->threads || !load->args) {
        free(load->threads);
        free(load->args);
        free(load);
        return -1;
    }
    atomic_store(&load->stop, 0);
    for (i = 0; i < nthreads; i++) {
        load->args[i].stop = &load->stop;
        load->args[i].churn = churn;
        load->args[i].index = i;
        if (port_thread_create(&load->threads[i], load_thread, &load->args[i],
                               PORT_SCHED_NORMAL, NULL) != 0) {
            atomic_store(&load->stop, 1);
            while (--i >= 0) {
                pthread_join(load->threads[i], NULL);
            }
            free(load->threads);
            free(load->args);
            free(load);
            perror("load_gen thread");
            return -1;
        }
    }
    fprintf(stderr, "load_gen threads=%d churn=%d sched=SCHED_OTHER\n",
            nthreads, churn);
    *out = load;
    return 0;
}

void load_gen_stop(load_gen_t *load)
{
    int i;

    if (!load) {
        return;
    }
    atomic_store_explicit(&load->stop, 1, memory_order_release);
    for (i = 0; i < load->nthreads; i++) {
        pthread_join(load->threads[i], NULL);
    }
    free(load->threads);
    free(load->args);
    free(load);
}
