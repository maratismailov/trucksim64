#ifndef TRUCKSIM_PLATFORM_H
#define TRUCKSIM_PLATFORM_H

#include <ultra64.h>
#include <stdint.h>

static inline u32 phys_addr(const void *p) {
    return (u32)((uintptr_t)p & 0x1FFFFFFFu);
}

OSMesgQueue *platform_get_si_mq(void);
OSMesgQueue *platform_get_vi_mq(void);
OSMesgQueue *platform_get_sp_mq(void);
OSMesgQueue *platform_get_dp_mq(void);

#endif /* TRUCKSIM_PLATFORM_H */
