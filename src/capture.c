#include "capture.h"

#include "port.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static int64_t percentile_sorted(const int64_t *v, size_t n, double pct)
{
    double idx;
    size_t i;

    if (n == 0) {
        return 0;
    }
    idx = (pct / 100.0) * (double)(n - 1);
    i = (size_t)idx;
    if (i >= n) {
        i = n - 1;
    }
    return v[i];
}

int capture_open(capture_t *cap, const char *csv_path, const char *mode)
{
    int fd;
    const char *name = port_shm_name();

    memset(cap, 0, sizeof *cap);
    cap->shm_fd = -1;
    snprintf(cap->mode, sizeof cap->mode, "%s", mode);

    cap->fp = fopen(csv_path, "w");
    if (!cap->fp) {
        fprintf(stderr, "open %s: %s\n", csv_path, strerror(errno));
        return -1;
    }
    fprintf(cap->fp,
            "mode,t_target_ns,t_actual_ns,error_ns,omega_at_capture,omega_min_true\n");
    fflush(cap->fp);

    shm_unlink(name);
    fd = shm_open(name, O_CREAT | O_RDWR, 0600);
    if (fd == -1) {
        fprintf(stderr, "shm_open %s (%s): %s\n", name, port_shm_path(),
                strerror(errno));
        fclose(cap->fp);
        cap->fp = NULL;
        return -1;
    }
    if (ftruncate(fd, (off_t)sizeof(gpio_cam_t)) == -1) {
        perror("ftruncate gpio_cam");
        close(fd);
        fclose(cap->fp);
        cap->fp = NULL;
        return -1;
    }
    cap->gpio = mmap(NULL, sizeof(gpio_cam_t), PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    if (cap->gpio == MAP_FAILED) {
        perror("mmap gpio_cam");
        close(fd);
        fclose(cap->fp);
        cap->fp = NULL;
        cap->gpio = NULL;
        return -1;
    }
    cap->shm_fd = fd;
    memset(cap->gpio, 0, sizeof *cap->gpio);
    cap->gpio->magic = GPIO_CAM_MAGIC;
    cap->gpio->version = 1;
    snprintf(cap->gpio->mode, sizeof cap->gpio->mode, "%s", mode);
    atomic_store(&cap->gpio->seq, 0u);
    atomic_store(&cap->gpio->level, 0u);
    atomic_store(&cap->gpio->t_edge_ns, 0ULL);
    atomic_store(&cap->gpio->t_target_ns, 0ULL);

    fprintf(stderr, "gpio shm %s (shm_open \"%s\")\n", port_shm_path(), name);
    return 0;
}

void capture_fire(capture_t *cap, const flight_config_t *plant, uint64_t t_target_ns)
{
    uint64_t t_actual = port_now_ns();
    uint64_t t_min = flight_nearest_min_ns(plant, t_actual);
    double omega = flight_omega_clean(plant, t_actual);
    double omega_min = flight_omega_clean(plant, t_min);
    int64_t error = (int64_t)t_actual - (int64_t)t_target_ns;
    uint32_t level;

    level = atomic_fetch_xor(&cap->gpio->level, 1u) ^ 1u;
    (void)level;
    atomic_store_explicit(&cap->gpio->t_edge_ns, t_actual, memory_order_relaxed);
    atomic_store_explicit(&cap->gpio->t_target_ns, t_target_ns, memory_order_relaxed);
    atomic_fetch_add_explicit(&cap->gpio->seq, 1u, memory_order_release);

    fprintf(cap->fp, "%s,%" PRIu64 ",%" PRIu64 ",%" PRId64 ",%.8f,%.8f\n",
            cap->mode, t_target_ns, t_actual, error, omega, omega_min);
    fflush(cap->fp);

    if (cap->nerrors + 1 > cap->errors_cap) {
        size_t cap_n = cap->errors_cap ? cap->errors_cap * 2 : 256;
        int64_t *grown = realloc(cap->errors, cap_n * sizeof *grown);
        if (grown) {
            cap->errors = grown;
            cap->errors_cap = cap_n;
        }
    }
    if (cap->errors && cap->nerrors < cap->errors_cap) {
        cap->errors[cap->nerrors++] = error;
        cap->omega_sum += omega;
    }
}

void capture_summary(const capture_t *cap)
{
    int64_t *sorted;
    size_t n;
    int64_t p50, p99, max_e, min_e;
    double omega_mean;

    n = cap->errors ? cap->nerrors : 0;
    if (n == 0) {
        fprintf(stderr, "result mode=%s events=0\n", cap->mode);
        return;
    }
    sorted = malloc(n * sizeof *sorted);
    if (!sorted) {
        fprintf(stderr, "result mode=%s events=%zu (no percentile buffer)\n",
                cap->mode, cap->nerrors);
        return;
    }
    memcpy(sorted, cap->errors, n * sizeof *sorted);
    qsort(sorted, n, sizeof *sorted, cmp_i64);
    p50 = percentile_sorted(sorted, n, 50.0);
    p99 = percentile_sorted(sorted, n, 99.0);
    min_e = sorted[0];
    max_e = sorted[n - 1];
    omega_mean = cap->omega_sum / (double)cap->nerrors;
    fprintf(stderr,
            "result mode=%s events=%zu error_ns_min=%" PRId64
            " error_ns_p50=%" PRId64 " error_ns_p99=%" PRId64
            " error_ns_max=%" PRId64 " omega_mean=%.6f\n",
            cap->mode, cap->nerrors, min_e, p50, p99, max_e, omega_mean);
    free(sorted);
}

void capture_close(capture_t *cap)
{
    if (cap->fp) {
        fclose(cap->fp);
        cap->fp = NULL;
    }
    if (cap->gpio && cap->gpio != MAP_FAILED) {
        munmap(cap->gpio, sizeof(gpio_cam_t));
        cap->gpio = NULL;
    }
    if (cap->shm_fd >= 0) {
        close(cap->shm_fd);
        cap->shm_fd = -1;
    }
    shm_unlink(port_shm_name());
    free(cap->errors);
    cap->errors = NULL;
}
