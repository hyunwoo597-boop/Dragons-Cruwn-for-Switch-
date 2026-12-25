/* Kernel event flags (sceKernel*EventFlag), adapted from gr2_pc's runtime_tlg.c.
 * Waiter-queue and single-waiter EPERM semantics from odin-sphere-leifthrasir-pc
 * commit aacc8e2 (GPL-2.0): Odin's LIGHTCALC worker handshake spins on that EPERM. */
#define _GNU_SOURCE
#include "nx/nx_wait.h"
#include "runtime.h"
#ifdef __SWITCH__
#include "nx/nx_platform.h"
#define ODIN_FAST nx_odin_fast
/* Time until the calling thread's next return from sceVideoOutWaitVblank, less a safety margin; 0 when late (video_out.cpp). */
uint64_t dcp_vblank_slack_ns(void);
#else
#define ODIN_FAST 0
#endif
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
#define KERR_ESRCH KERR(3)
#define KERR_EPERM KERR(1)
#define KERR_EBUSY KERR(16)
#define KERR_EINVAL KERR(22)
#define KERR_ENOMEM KERR(12)
#define KERR_ETIMEDOUT KERR(60)
#define KERR_ECANCELED KERR(85)

#define EF_MAGIC UINT32_C(0x45564654)
#define EF_ATTR_MULTI 0x20
#define EF_WAIT_AND 1
#define EF_WAIT_OR 2
#define EF_CLEAR_ALL 0x10
#define EF_CLEAR_PAT 0x20
typedef struct EfWaiter {
    uint64_t pattern, result;
    uint32_t mode;
    int released, canceled;
    struct EfWaiter *next;
} EfWaiter;
typedef struct {
    uint32_t magic, attr;
    uint64_t bits;
    int waiters, deleted; /* waiters: threads inside ef_wait, which still read the object */
    struct EfWaiter *queue; /* blocked waiters not yet satisfied, oldest first */
    pthread_mutex_t lock;
    pthread_cond_t cond;
    char name[32];
    int render_gate, pollers; /* Odin Sphere's RenderDLEventFlag; polls waiting for its bits to clear */
    pthread_cond_t cleared;
} EventFlag;

static ABI int32_t ef_create(EventFlag **out,const char *name,uint32_t attr,uint64_t init,const void *param) {
    (void)param;
    if (!out || (attr & ~UINT32_C(0x33))) return KERR_EINVAL;
    EventFlag *ef=calloc(1,sizeof(*ef));
    if (!ef) return KERR_ENOMEM;
    ef->magic=EF_MAGIC; ef->attr=attr; ef->bits=init;
    pthread_mutex_init(&ef->lock,NULL);
    pthread_cond_init(&ef->cond,NULL);
    pthread_cond_init(&ef->cleared,NULL);
    snprintf(ef->name,sizeof(ef->name),"%s",name ? name : "");
#ifdef __SWITCH__
    if (!strcmp(ef->name,"RenderDLEventFlag") && !strcmp(nx_platform_root(),"sdmc:/switch/ps4nx/CUSA03873")) {
        const char *v=getenv("DCP_RENDER_CATCH");
        ef->render_gate=!(v && v[0]=='0');
        nx_platform_trace("Odin: late frames %s\n",ef->render_gate ? "caught in the spare time of a tick" : "skipped");
    }
#endif
    *out=ef; return 0;
}
static int ef_valid(const EventFlag *ef) { return ef && ef->magic==EF_MAGIC && !ef->deleted; }
static ABI int32_t ef_delete(EventFlag *ef) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    pthread_mutex_lock(&ef->lock);
    ef->deleted=1;
    pthread_cond_broadcast(&ef->cond);
    pthread_cond_broadcast(&ef->cleared);
    int busy=ef->waiters+ef->pollers;
    pthread_mutex_unlock(&ef->lock);
    /* Waiters return ESRCH; the object is leaked if any were blocked, since they still read it. */
    if (!busy) { ef->magic=0; pthread_cond_destroy(&ef->cond); pthread_cond_destroy(&ef->cleared); pthread_mutex_destroy(&ef->lock); free(ef); }
    return 0;
}
static int ef_match(uint64_t bits,uint64_t pattern,uint32_t mode) {
    return (mode & EF_WAIT_AND) ? (bits & pattern)==pattern : (bits & pattern)!=0;
}
static void ef_consume(EventFlag *ef,uint64_t pattern,uint32_t mode,uint64_t *result) {
    if (result) *result=ef->bits;
    if (mode & EF_CLEAR_ALL) ef->bits=0;
    else if (mode & EF_CLEAR_PAT) ef->bits&=~pattern;
}
static int ef_single_in_use(const EventFlag *ef) { return ef->queue && !(ef->attr & EF_ATTR_MULTI); }
static void ef_unlink(EventFlag *ef,EfWaiter *w) {
    for (EfWaiter **link=&ef->queue;*link;link=&(*link)->next)
        if (*link==w) { *link=w->next; return; }
}
/* Satisfied waiters are released by the setter, as the kernel does: their clear mode applies at once and
 * they stop counting as waiters before they run, so a poll right after the set cannot report EPERM. */
static ABI int32_t ef_set(EventFlag *ef,uint64_t bits) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    pthread_mutex_lock(&ef->lock);
    int woken=0;
    ef->bits|=bits;
    for (EfWaiter **link=&ef->queue;*link;) {
        EfWaiter *w=*link;
        if (!ef_match(ef->bits,w->pattern,w->mode)) { link=&w->next; continue; }
        ef_consume(ef,w->pattern,w->mode,&w->result);
        w->released=1; *link=w->next; woken=1;
    }
    if (woken) pthread_cond_broadcast(&ef->cond);
    pthread_mutex_unlock(&ef->lock);
    return 0;
}
static ABI int32_t ef_clear(EventFlag *ef,uint64_t mask) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    pthread_mutex_lock(&ef->lock);
    ef->bits&=mask;
    if (ef->pollers) pthread_cond_broadcast(&ef->cleared);
    pthread_mutex_unlock(&ef->lock);
    return 0;
}
/* sceKernelCancelEventFlag: the waiters return ECANCELED, the bits become `pattern`. */
static ABI int32_t ef_cancel(EventFlag *ef,uint64_t pattern,int32_t *waiters) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    pthread_mutex_lock(&ef->lock);
    int32_t count=0;
    for (EfWaiter *w=ef->queue;w;w=w->next) { w->canceled=1; w->result=pattern; ++count; }
    ef->queue=NULL;
    if (waiters) *waiters=count;
    ef->bits=pattern;
    pthread_cond_broadcast(&ef->cond);
    pthread_cond_broadcast(&ef->cleared);
    pthread_mutex_unlock(&ef->lock);
    return 0;
}
static int ef_mode_ok(uint32_t mode) {
    uint32_t wait=mode & 3, clear=mode & 0x30;
    return (wait==EF_WAIT_AND || wait==EF_WAIT_OR) && clear!=0x30 && !(mode & ~UINT32_C(0x33));
}
#ifdef __SWITCH__
/* Odin Sphere's main loop runs at 60 Hz and asks once per tick whether the render thread is done (its bit cleared). A
 * render even 1 ms late lost the whole tick: 18 ms of drawing showed as 33 ms. The loop sleeps out the rest of the tick
 * right after this poll, so the poll waits for the render in that spare time instead; the game's speed is unchanged.
 * RENDER_CATCH=0 in nx.ini turns it off. Called with the lock held. */
static void render_catch(EventFlag *ef,uint64_t pattern,uint32_t mode) {
    static unsigned polls,caught,skipped;
    static uint64_t waited_ns;
    if (ef_match(ef->bits,pattern,mode)) {
        const uint64_t slack=dcp_vblank_slack_ns();
        if (slack) {
            struct timespec start,deadline,now;
            clock_gettime(CLOCK_REALTIME,&start);
            const uint64_t ns=(uint64_t)start.tv_nsec+slack;
            deadline.tv_sec=start.tv_sec+(time_t)(ns/1000000000); deadline.tv_nsec=(long)(ns%1000000000);
            ++ef->pollers;
            while (!ef->deleted && ef_match(ef->bits,pattern,mode))
                if (pthread_cond_timedwait(&ef->cleared,&ef->lock,&deadline)==ETIMEDOUT) break;
            --ef->pollers;
            clock_gettime(CLOCK_REALTIME,&now);
            waited_ns+=(uint64_t)((int64_t)(now.tv_sec-start.tv_sec)*1000000000+(now.tv_nsec-start.tv_nsec));
        }
        if (ef_match(ef->bits,pattern,mode)) ++skipped; else ++caught;
    }
    if (++polls>=1800) { /* two polls per drawn frame, one per skipped tick */
        nx_platform_trace("OdinCatch: ticks=%u drawn=%u caught=%u skipped=%u waited=%.1fms\n",polls-(polls-skipped)/2,
                          (polls-skipped)/2,caught,skipped,caught+skipped ? waited_ns/1e6/(caught+skipped) : 0.0);
        polls=caught=skipped=0; waited_ns=0;
    }
}
#endif
static ABI int32_t ef_poll(EventFlag *ef,uint64_t pattern,uint32_t mode,uint64_t *result) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    if (!pattern || !ef_mode_ok(mode)) return KERR_EINVAL;
    pthread_mutex_lock(&ef->lock);
#ifdef __SWITCH__
    if (ef->render_gate) render_catch(ef,pattern,mode);
#endif
    int32_t r=0;
    /* Odin spins on this EPERM to learn that its single-waiter worker is parked (LIGHTCALC). */
    if (ef_single_in_use(ef)) r=KERR_EPERM;
    else if (ef_match(ef->bits,pattern,mode)) ef_consume(ef,pattern,mode,result);
    else { r=KERR_EBUSY; if (result) *result=ef->bits; }
    pthread_mutex_unlock(&ef->lock);
    return r;
}
static ABI int32_t ef_wait(EventFlag *ef,uint64_t pattern,uint32_t mode,uint64_t *result,uint32_t *timeout_us) {
    if (!ef_valid(ef)) return KERR_ESRCH;
    if (!pattern || !ef_mode_ok(mode)) return KERR_EINVAL;
    pthread_mutex_lock(&ef->lock);
    if (ef_single_in_use(ef)) { pthread_mutex_unlock(&ef->lock); return KERR_EPERM; }
    struct timespec start, deadline;
    if (!ODIN_FAST || timeout_us) clock_gettime(CLOCK_REALTIME,&start);
    if (timeout_us) {
        uint64_t ns=(uint64_t)start.tv_nsec+(uint64_t)*timeout_us*1000;
        deadline.tv_sec=start.tv_sec+(time_t)(ns/1000000000); deadline.tv_nsec=(long)(ns%1000000000);
    }
    int32_t r=0;
    EfWaiter self={.pattern=pattern,.mode=mode};
    ++ef->waiters;
    if (ef_match(ef->bits,pattern,mode)) { ef_consume(ef,pattern,mode,&self.result); self.released=1; }
    else {
        EfWaiter **tail=&ef->queue;
        while (*tail) tail=&(*tail)->next;
        *tail=&self;
        while (!self.released && !self.canceled && !ef->deleted) {
            NXW_BEGIN();
            int e=timeout_us ? pthread_cond_timedwait(&ef->cond,&ef->lock,&deadline) : pthread_cond_wait(&ef->cond,&ef->lock);
            NXW_END(NXW_FLAG);
            if (e==ETIMEDOUT && !self.released && !self.canceled) { r=KERR_ETIMEDOUT; break; }
        }
        if (!self.released && !self.canceled) ef_unlink(ef,&self);
    }
    --ef->waiters;
    if (self.released) { r=0; if (result) *result=self.result; }
    else if (ef->deleted) r=KERR_ESRCH;
    else if (self.canceled) { r=KERR_ECANCELED; if (result) *result=self.result; }
    else if (result) *result=ef->bits;
    pthread_mutex_unlock(&ef->lock);
    if (timeout_us) {
        if (r==KERR_ETIMEDOUT) *timeout_us=0;
        else {
            struct timespec now; clock_gettime(CLOCK_REALTIME,&now);
            int64_t spent=(int64_t)(now.tv_sec-start.tv_sec)*1000000+(now.tv_nsec-start.tv_nsec)/1000;
            *timeout_us=spent>=(int64_t)*timeout_us ? 0 : (uint32_t)(*timeout_us-spent);
        }
    }
    return r;
}

static const RuntimeExport exports[] = {
    {"sceKernelCreateEventFlag", ef_create}, {"sceKernelDeleteEventFlag", ef_delete},
    {"sceKernelSetEventFlag", ef_set}, {"sceKernelClearEventFlag", ef_clear},
    {"sceKernelPollEventFlag", ef_poll}, {"sceKernelWaitEventFlag", ef_wait},
    {"sceKernelCancelEventFlag", ef_cancel},
};
uintptr_t runtime_eventflag_resolve(const char *name) { return RUNTIME_LOOKUP(exports, name); }
