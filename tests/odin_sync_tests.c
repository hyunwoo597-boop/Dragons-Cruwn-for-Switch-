/* Focused host test for the Odin event-flag + thread-cancellation fixes,
 * linked against the modified DQP-NX runtime sources. Adapted from the
 * odin-sphere-leifthrasir-pc runtime sync tests (GPL-2.0). */
#define _GNU_SOURCE
#include "runtime.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *nid) {
    for (size_t i = 0; i < count; ++i) if (!strcmp(table[i].name, nid)) return (uintptr_t)table[i].function;
    return 0;
}
void *runtime_stack_acquire(size_t size) { return aligned_alloc(16384, (size + 16383) & ~(size_t)16383); }
void runtime_stack_release(void *stack, size_t size) { (void)size; free(stack); }
void runtime_thread_keys_cleanup(void) {}

static void sleep_ms(unsigned ms) {
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
}
static int wait_for(const int *flag, unsigned ms) {
    for (unsigned waited = 0; !__atomic_load_n(flag, __ATOMIC_ACQUIRE); waited += 2) {
        if (waited >= ms) return 0;
        sleep_ms(2);
    }
    return 1;
}

/* event flags */
typedef int32_t (ABI *EfCreate)(void **, const char *, uint32_t, uint64_t, const void *);
typedef int32_t (ABI *EfOp)(void *);
typedef int32_t (ABI *EfSet)(void *, uint64_t);
typedef int32_t (ABI *EfPoll)(void *, uint64_t, uint32_t, uint64_t *);
typedef int32_t (ABI *EfWait)(void *, uint64_t, uint32_t, uint64_t *, uint32_t *);
#define EPERM_CODE ((int32_t)UINT32_C(0x80020001))
#define EBUSY_CODE ((int32_t)UINT32_C(0x80020010))
#define EF_SINGLE 0x10
#define EF_AND 0x01
#define EF_CLEAR_ALL 0x10
static EfCreate ef_create; static EfOp ef_delete; static EfSet ef_set; static EfPoll ef_poll; static EfWait ef_wait;

static void *light_flag;
static int light_quit, light_jobs, light_done, light_exit;
static void *light_worker(void *unused) {
    (void)unused;
    while (!__atomic_load_n(&light_quit, __ATOMIC_ACQUIRE)) {
        if (ef_wait(light_flag, 2, EF_AND | EF_CLEAR_ALL, NULL, NULL)) { ++failures; break; }
        __atomic_add_fetch(&light_done, 1, __ATOMIC_ACQ_REL);
        if (ef_set(light_flag, 1)) { ++failures; break; }
    }
    __atomic_store_n(&light_exit, 1, __ATOMIC_RELEASE);
    return NULL;
}
static void test_lightcalc_handshake(void) {
    CHECK(ef_create(&light_flag, "LIGHTCALC", EF_SINGLE, 1, NULL) == 0);
    pthread_t worker;
    CHECK(pthread_create(&worker, NULL, light_worker, NULL) == 0);
    for (int frame = 0; frame < 500; ++frame) {
        int32_t r; unsigned spins = 0;
        while ((r = ef_poll(light_flag, 1, EF_AND, NULL)) == EBUSY_CODE || r == 0) {
            if (++spins > 2000000) { puts("FAIL: LIGHTCALC worker never reported parked"); _exit(1); }
            if (spins % 1024 == 0) sleep_ms(1);
        }
        CHECK(r == EPERM_CODE);
        CHECK(__atomic_load_n(&light_done, __ATOMIC_ACQUIRE) == light_jobs);
        ++light_jobs;
        CHECK(ef_set(light_flag, 2) == 0);
    }
    __atomic_store_n(&light_quit, 1, __ATOMIC_RELEASE);
    for (unsigned waited = 0; !__atomic_load_n(&light_exit, __ATOMIC_ACQUIRE); ++waited) {
        if (waited > 2000) { puts("FAIL: LIGHTCALC teardown"); _exit(1); }
        if (ef_poll(light_flag, 1, EF_AND, NULL) == EPERM_CODE) ef_set(light_flag, 2);
        sleep_ms(1);
    }
    pthread_join(worker, NULL);
    CHECK(light_done >= light_jobs);
    CHECK(ef_delete(light_flag) == 0);
    printf("lightcalc handshake: %d jobs done\n", light_jobs);
}

/* guest threads */
typedef int32_t (ABI *ThrCreate)(void **, void **, void *(ABI *)(void *), void *, const char *);
typedef int32_t (ABI *ThrJoin)(void *, void **);
typedef int32_t (ABI *ThrCancel)(void *);
typedef int32_t (ABI *MutexOp)(void **);
typedef int32_t (ABI *CondInit)(void **, void **, const char *);
typedef int32_t (ABI *CondWait)(void **, void **);
static ThrCreate thr_create; static ThrJoin thr_join; static ThrCancel thr_cancel;
static MutexOp mutex_lock_fn, mutex_unlock_fn;
static CondInit cond_init_fn; static CondWait cond_wait_fn;

typedef struct { int started, after; void *mutex, *cond; } Shared;
static void *ABI sleeps_long(void *p) {
    Shared *s = p;
    __atomic_store_n(&s->started, 1, __ATOMIC_RELEASE);
    runtime_thread_sleep_ns(UINT64_C(5000000000));
    __atomic_store_n(&s->after, 1, __ATOMIC_RELEASE);
    return (void *)(uintptr_t)42;
}
static void *ABI waits_on_cond(void *p) {
    Shared *s = p;
    mutex_lock_fn(&s->mutex);
    __atomic_store_n(&s->started, 1, __ATOMIC_RELEASE);
    cond_wait_fn(&s->cond, &s->mutex);
    __atomic_store_n(&s->after, 1, __ATOMIC_RELEASE);
    mutex_unlock_fn(&s->mutex);
    return (void *)(uintptr_t)7;
}
static void test_cancel_sleeping(void) {
    Shared s = {0}; void *thread = NULL, *result = NULL;
    CHECK(thr_create(&thread, NULL, sleeps_long, &s, "sleeper") == 0);
    CHECK(wait_for(&s.started, 2000));
    sleep_ms(30);
    CHECK(thr_cancel(thread) == 0);
    CHECK(thr_join(thread, &result) == 0 && result == (void *)1);
    CHECK(!__atomic_load_n(&s.after, __ATOMIC_ACQUIRE));
    puts("cancel sleeping: ok");
}
static void test_cancel_cond_wait(void) {
    for (int round = 0; round < 50; ++round) {
        Shared s = {0}; void *thread = NULL, *result = NULL;
        typedef int32_t (ABI *MutexInit)(void **, void **, const char *);
        MutexInit mi = (MutexInit)runtime_mutex_resolve("cmo1RIYva9o#libkernel");
        CHECK(mi(&s.mutex, NULL, "m") == 0);
        CHECK(cond_init_fn(&s.cond, NULL, "c") == 0);
        CHECK(thr_create(&thread, NULL, waits_on_cond, &s, "condwaiter") == 0);
        if (round % 2) sleep_ms(1);
        CHECK(thr_cancel(thread) == 0);
        CHECK(thr_join(thread, &result) == 0 && result == (void *)1);
        CHECK(!__atomic_load_n(&s.after, __ATOMIC_ACQUIRE));
    }
    puts("cancel cond wait x50: ok");
}

int main(void) {
    ef_create = (EfCreate)runtime_eventflag_resolve("sceKernelCreateEventFlag");
    ef_delete = (EfOp)runtime_eventflag_resolve("sceKernelDeleteEventFlag");
    ef_set = (EfSet)runtime_eventflag_resolve("sceKernelSetEventFlag");
    ef_poll = (EfPoll)runtime_eventflag_resolve("sceKernelPollEventFlag");
    ef_wait = (EfWait)runtime_eventflag_resolve("sceKernelWaitEventFlag");
    thr_create = (ThrCreate)runtime_thread_resolve("6UgtwV+0zb4#libkernel");
    thr_join = (ThrJoin)runtime_thread_resolve("onNY9Byn-W8#libkernel");
    thr_cancel = (ThrCancel)runtime_thread_resolve("qBDmpCyGssE#libkernel");
    mutex_lock_fn = (MutexOp)runtime_mutex_resolve("9UK1vLZQft4#libkernel");
    mutex_unlock_fn = (MutexOp)runtime_mutex_resolve("tn3VlD0hG60#libkernel");
    cond_init_fn = (CondInit)runtime_mutex_resolve("2Tb92quprl0#libkernel");
    cond_wait_fn = (CondWait)runtime_mutex_resolve("WKAXJ4XBPQ4#libkernel");
    if (!ef_create || !thr_create || !cond_wait_fn) { puts("FAIL: resolve"); return 1; }
    test_lightcalc_handshake();
    test_cancel_sleeping();
    test_cancel_cond_wait();
    if (failures) { printf("%d check(s) failed\n", failures); return 1; }
    puts("host sync test: all passed");
    return 0;
}
