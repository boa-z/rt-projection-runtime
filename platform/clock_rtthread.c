/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <rtthread.h>
#include <rthw.h>
#include "projection_rtthread.h"

#ifdef RTCARPLAY_SDK_INTEGRATION
#include "rtcp_rtthread.h"

/* Use the receiver epoch for its complete-message arrival timestamps. */
uint64_t projection_now_us(void)
{
    return rtcp_os_rtthread.now_us();
}
#else
/* RT-Thread ticks can start near wrap. Serialize extension across USB and video. */
uint64_t projection_now_us(void)
{
    static uint32_t previous;
    static uint64_t epoch;
    rt_base_t irq = rt_hw_interrupt_disable();
    uint32_t current = rt_tick_get_millisecond();
    if (current < previous)
        epoch += UINT64_C(1) << 32;
    previous = current;
    uint64_t ms = epoch + current;
    rt_hw_interrupt_enable(irq);
    return ms * 1000U;
}
#endif
