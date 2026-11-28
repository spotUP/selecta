/* Amiga-only link stubs for the SunVox 2 engine (I427e/I1503A segment Players/sel_sunvox2), the furnace amiga_stubs.c pattern.
 * The module runs the engine single threaded: PSYNTH_MULTITHREADED is off, NOSOUND starts no sound thread, and the toolchain's
 * libpthread is not linked (it needs its own startup code, which a -nostartfiles LoadSeg module does not run). So:
 * - pthread_create fails (EAGAIN), a thread never runs; the one runtime caller, the SpectraVoice recalc thread
 *   (psynths_spectravoice.cpp:1124), then keeps the samples rendered at load (line 757) when a controller changes.
 * - mutexes and semaphores are no-ops that succeed (one caller, nothing to wait for).
 * - m68k GCC 6 has no libatomic: the __atomic_*_4 calls are plain read-modify-write.
 * - select (stime_sleep, time.cpp:369) returns at once; snet/svideo global init are no-op bodies (net.cpp and video.cpp are
 *   not built; net.cpp needs <ifaddrs.h>). */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <exec/nodes.h> /* semaphore.h embeds struct Node without including it */
#include <pthread.h>
#include <semaphore.h>
#undef select

#define SEL_STR2(x) #x
#define SEL_STR(x) SEL_STR2(x)
/* asm labels: the __atomic_* names are GCC builtins and cannot be defined under their own names. */
#define SEL_SYM(n) __asm__(SEL_STR(__USER_LABEL_PREFIX__) #n)

int snet_global_init() { return 0; }
int snet_global_deinit() { return 0; }
int svideo_global_init() { return 0; }
int svideo_global_deinit() { return 0; }

extern "C" {

uint32_t sel_atomic_fetch_add_4(volatile void* p, uint32_t v, int order) SEL_SYM(__atomic_fetch_add_4);
uint32_t sel_atomic_fetch_sub_4(volatile void* p, uint32_t v, int order) SEL_SYM(__atomic_fetch_sub_4);
uint32_t sel_atomic_exchange_4(volatile void* p, uint32_t v, int order) SEL_SYM(__atomic_exchange_4);
bool sel_atomic_compare_exchange_4(volatile void* p, void* expected, uint32_t desired, bool weak, int ok, int fail)
    SEL_SYM(__atomic_compare_exchange_4);

uint32_t sel_atomic_fetch_add_4(volatile void* p, uint32_t v, int order)
{
    volatile uint32_t* q = (volatile uint32_t*)p;
    uint32_t old = *q;
    (void)order;
    *q = old + v;
    return old;
}
uint32_t sel_atomic_fetch_sub_4(volatile void* p, uint32_t v, int order)
{
    volatile uint32_t* q = (volatile uint32_t*)p;
    uint32_t old = *q;
    (void)order;
    *q = old - v;
    return old;
}
uint32_t sel_atomic_exchange_4(volatile void* p, uint32_t v, int order)
{
    volatile uint32_t* q = (volatile uint32_t*)p;
    uint32_t old = *q;
    (void)order;
    *q = v;
    return old;
}
bool sel_atomic_compare_exchange_4(volatile void* p, void* expected, uint32_t desired, bool weak, int ok, int fail)
{
    volatile uint32_t* q = (volatile uint32_t*)p;
    uint32_t* e = (uint32_t*)expected;
    (void)weak;
    (void)ok;
    (void)fail;
    if (*q == *e) {
        *q = desired;
        return true;
    }
    *e = *q;
    return false;
}

int pthread_attr_init(pthread_attr_t*) { return 0; }
int pthread_attr_destroy(pthread_attr_t*) { return 0; }
int pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*) { return EAGAIN; }
void pthread_exit(void*) { abort(); } /* only a thread body calls it, and no thread runs */
int pthread_join(pthread_t, void**) { return 0; }
int pthread_cancel(pthread_t) { return 0; }
void pthread_testcancel(void) {}
int pthread_mutexattr_init(pthread_mutexattr_t*) { return 0; }
int pthread_mutexattr_destroy(pthread_mutexattr_t*) { return 0; }
int pthread_mutexattr_settype(pthread_mutexattr_t*, int) { return 0; }
int pthread_mutex_init(pthread_mutex_t*, const pthread_mutexattr_t*) { return 0; }
int pthread_mutex_destroy(pthread_mutex_t*) { return 0; }
int pthread_mutex_lock(pthread_mutex_t*) { return 0; }
int pthread_mutex_trylock(pthread_mutex_t*) { return 0; }
int pthread_mutex_unlock(pthread_mutex_t*) { return 0; }

static sem_t* sel_sem_dummy = (sem_t*)&sel_sem_dummy;
sem_t* sem_open(const char*, int, mode_t, unsigned int) { return sel_sem_dummy; }
int sem_close(sem_t*) { return 0; }
int sem_init(sem_t*, int, unsigned int) { return 0; }
int sem_destroy(sem_t*) { return 0; }
int sem_wait(sem_t*) { return 0; }
int sem_trywait(sem_t*) { return 0; }
int sem_timedwait(sem_t*, const struct timespec*) { return 0; }
int sem_post(sem_t*) { return 0; }

/* shortcut: no sleep, stime_sleep returns at once; upgrade to dos.library Delay() if a wait loop ever runs here. */
int select(int, fd_set*, fd_set*, fd_set*, struct timeval*) { return 0; }

} /* extern "C" */
