# SPDX-License-Identifier: GPL-3.0-or-later
import os
from building import *

cwd = GetCurrentDir()
src = Glob('platform/projection_owner.c')
cpppath = [cwd + '/include', cwd + '/platform', cwd + '/app']
if GetDepend('RTCARPLAY_VIDEO') or GetDepend('PROJECTION_RTTHREAD_AA_TCP'):
    src += Glob('platform/video_core_rtthread.c') + Glob('platform/clock_rtthread.c')
    if GetDepend('RTCARPLAY_VIDEO'):
        src += Glob('platform/video_sink_rtthread.c')
    if not GetDepend('PROJECTION_EXTERNAL_VIDEO'):
        src += Glob('platform/artinchip/lubanlite/video.c')
if (GetDepend('LPKG_RT_CARPLAY_LUBANLITE_WIFI') or
        GetDepend('LPKG_RT_CARPLAY_LUBANLITE_USB') or
        GetDepend('PROJECTION_RTTHREAD_AA_TCP')):
    if not GetDepend('PROJECTION_EXTERNAL_RANDOM'):
        src += Glob('platform/rtcp_random_lubanlite.c')

if GetDepend('LPKG_RT_CARPLAY_LUBANLITE_USB') or GetDepend('PROJECTION_RTTHREAD_AA_USB'):
    try:
        configured = GetConfigValue('PROJECTION_CHERRYUSB_DIR')
    except KeyError:
        configured = ''
    usb_root = os.environ.get('CHERRYUSB_ROOT') or (configured or '').strip('"')
    if usb_root:
        usb_root = os.path.abspath(os.path.join(Dir('#').abspath, usb_root))
        if not os.path.isfile(os.path.join(usb_root, 'core', 'usbh_core.h')):
            raise RuntimeError('CherryUSB core/usbh_core.h missing under ' + usb_root)
    else:
        usb_root = os.path.join(Dir('#').abspath, 'packages', 'third-party', 'cherryusb')
    if os.path.isdir(usb_root):
        cpppath += [os.path.join(usb_root, sub) for sub in ('common', 'core', 'class/hub')]
    src += Glob('platform/projection_usb_cherryusb.c')

if GetDepend('PROJECTION_RTTHREAD_AA_TCP'):
    src += Glob('app/androidauto_h264.c') + Glob('platform/androidauto_tcp_rtthread.c')
    if GetDepend('PROJECTION_RTTHREAD_AA_USB'):
        src += Glob('platform/androidauto_usb_cherryusb.c')
    if GetDepend('PROJECTION_RTTHREAD_AA_WIRELESS'):
        src += Glob('platform/androidauto_wireless_rtthread.c')
    if GetDepend('RTCARPLAY_DEMO_LAUNCHER'):
        src += Glob('app/androidauto_track.c') + Glob('app/androidauto_phone.c')

group = DefineGroup('Projection backends', src, depend=[''], CPPPATH=cpppath)
if GetDepend('PROJECTION_CARPLAY') or GetDepend('RTCARPLAY_SDK_INTEGRATION'):
    group += SConscript('carplay.scons')
Return('group')
