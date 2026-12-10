// SPDX-License-Identifier: GPL-2.0
/*
 * Ferry: work items. Linux runs a driver's work on a kernel worker thread when its delay is up;
 * here each work item gets its own thread, started the first time it is queued. The rules
 * that matter to a driver are Linux's: queueing work that is already pending does nothing
 * (mod_delayed_work() re-arms it instead), and the _sync cancel waits for a running item.
 */
#include <ferry/kernel.h>

struct ferry_work {
    pthread_t thread;
    pthread_mutex_t m;
    pthread_cond_t c;
    bool pending;
    bool running;
    s64 due_ns;
};

static struct workqueue_struct the_wq;
struct workqueue_struct *system_wq = &the_wq;
static pthread_mutex_t create_lock = PTHREAD_MUTEX_INITIALIZER;

static struct timespec ns_to_timespec(s64 ns)
{
    struct timespec ts = { .tv_sec = (time_t)(ns / NSEC_PER_SEC), .tv_nsec = (long)(ns % NSEC_PER_SEC) };

    return ts;
}

static void *worker(void *arg)
{
    struct work_struct *w = arg;
    struct ferry_work *fw = w->fw;

    pthread_mutex_lock(&fw->m);
    for (;;) {
        while (!fw->pending)
            pthread_cond_wait(&fw->c, &fw->m);
        if (ktime_get_ns() < fw->due_ns) {
            struct timespec due = ns_to_timespec(fw->due_ns);

            pthread_cond_timedwait(&fw->c, &fw->m, &due);
            continue;           /* re-check: cancelled, re-armed or due */
        }
        fw->pending = false;
        fw->running = true;
        pthread_mutex_unlock(&fw->m);
        w->func(w);
        pthread_mutex_lock(&fw->m);
        fw->running = false;
        pthread_cond_broadcast(&fw->c);
    }
    return NULL;
}

static struct ferry_work *work_state(struct work_struct *w)
{
    pthread_mutex_lock(&create_lock);
    if (!w->fw) {
        struct ferry_work *fw = calloc(1, sizeof(*fw));
        pthread_condattr_t a;

        if (!fw)
            abort();            /* a driver cannot be told that queueing failed */
        pthread_mutex_init(&fw->m, NULL);
        pthread_condattr_init(&a);
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        pthread_cond_init(&fw->c, &a);
        pthread_condattr_destroy(&a);
        w->fw = fw;
        if (pthread_create(&fw->thread, NULL, worker, w) != 0)
            abort();
    }
    pthread_mutex_unlock(&create_lock);
    return w->fw;
}

bool ferry_queue_work(struct work_struct *w, unsigned long delay, bool modify)
{
    struct ferry_work *fw = work_state(w);
    bool queued;

    pthread_mutex_lock(&fw->m);
    queued = !fw->pending;
    if (queued || modify) {
        fw->pending = true;
        fw->due_ns = ktime_get_ns() + (s64)delay * (NSEC_PER_SEC / HZ);
        pthread_cond_broadcast(&fw->c);
    }
    pthread_mutex_unlock(&fw->m);
    return modify ? !queued : queued;
}

bool ferry_cancel_work(struct work_struct *w, bool wait)
{
    struct ferry_work *fw = w->fw;
    bool was;

    if (!fw)
        return false;
    pthread_mutex_lock(&fw->m);
    was = fw->pending;
    fw->pending = false;
    pthread_cond_broadcast(&fw->c);
    while (wait && fw->running)
        pthread_cond_wait(&fw->c, &fw->m);
    pthread_mutex_unlock(&fw->m);
    return was;
}

void flush_work(struct work_struct *w)
{
    struct ferry_work *fw = w->fw;

    if (!fw)
        return;
    pthread_mutex_lock(&fw->m);
    while (fw->pending || fw->running)
        pthread_cond_wait(&fw->c, &fw->m);
    pthread_mutex_unlock(&fw->m);
}
