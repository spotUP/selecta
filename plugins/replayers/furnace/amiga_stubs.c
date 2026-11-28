/* Amiga-only link stubs for the Furnace engine (I427e/I1503A segment Players/sel_furnace).
 * libnix has no getpwuid and m68k GCC 6 has no libatomic. The engine runs single threaded here (amiga_thread/ stand-ins,
 * dummy audio backend), so the atomics are plain read-modify-write; getpwuid returning NULL sends
 * DivEngine::initConfDir() to its "." fallback (configEngine.cpp:75). */
#include <stdint.h>
#include <stddef.h>

#define SEL_STR2(x) #x
#define SEL_STR(x) SEL_STR2(x)
/* asm labels: the __atomic_* names are GCC builtins and cannot be defined under their own C names. */
#define SEL_SYM(n) __asm__(SEL_STR(__USER_LABEL_PREFIX__) #n)

struct passwd;
struct passwd *getpwuid(unsigned int uid);
uint16_t sel_atomic_fetch_add_2(volatile void *p, uint16_t v, int order) SEL_SYM(__atomic_fetch_add_2);
uint32_t sel_atomic_fetch_add_4(volatile void *p, uint32_t v, int order) SEL_SYM(__atomic_fetch_add_4);
uint32_t sel_atomic_fetch_sub_4(volatile void *p, uint32_t v, int order) SEL_SYM(__atomic_fetch_sub_4);

struct passwd *getpwuid(unsigned int uid)
{
    (void)uid;
    return NULL;
}

uint16_t sel_atomic_fetch_add_2(volatile void *p, uint16_t v, int order)
{
    volatile uint16_t *q = (volatile uint16_t *)p;
    uint16_t old = *q;
    (void)order;
    *q = (uint16_t)(old + v);
    return old;
}

uint32_t sel_atomic_fetch_add_4(volatile void *p, uint32_t v, int order)
{
    volatile uint32_t *q = (volatile uint32_t *)p;
    uint32_t old = *q;
    (void)order;
    *q = old + v;
    return old;
}

uint32_t sel_atomic_fetch_sub_4(volatile void *p, uint32_t v, int order)
{
    volatile uint32_t *q = (volatile uint32_t *)p;
    uint32_t old = *q;
    (void)order;
    *q = old - v;
    return old;
}
