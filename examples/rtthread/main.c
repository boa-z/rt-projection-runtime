/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <rtthread.h>

#ifndef RTCARPLAY_SDK_INTEGRATION
int main(void)
{
#ifdef PROJECTION_RTTHREAD_AA_TCP
    rt_kprintf("Android Auto ready. Use aa_video start IPV4 PORT\n");
#endif
    return 0;
}
#else
#include "connection_manager.h"
#include "rtcp/rtcp.h"
#ifdef RTCARPLAY_OTA
#include "ota_lubanlite.h"
#endif

int main(void)
{
    int result = carplay_connection_manager_start();
    if (result != RTCP_OK)
    {
        rt_kprintf("Projection startup failed (%d)\n", result);
        return result;
    }
#ifdef RTCARPLAY_OTA
    carplay_ota_boot_health_ready();
#endif
    return 0;
}
#endif
