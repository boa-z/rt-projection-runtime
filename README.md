[English](README.md) | [简体中文](README.zh-CN.md)

# rt-projection-runtime

Run CarPlay and Android Auto receivers on Linux or integrate the D213 Luban-Lite RT-Thread backends into your own application. The [reference HMI](https://github.com/boa-z/rt-carplay-demo) consumes this repository. The protocol SDKs remain separate dependencies.

## Protocol selection

| Profile | Linux CMake | Luban-Lite Kconfig |
| --- | --- | --- |
| CarPlay | PROJECTION_CARPLAY=ON, PROJECTION_ANDROIDAUTO=OFF | PROJECTION_CARPLAY=y, PROJECTION_RTTHREAD_AA_TCP=n |
| Android Auto | PROJECTION_CARPLAY=OFF, PROJECTION_ANDROIDAUTO=ON | PROJECTION_CARPLAY=n, LPKG_USING_RT_ANDROIDAUTO=y, PROJECTION_RTTHREAD_AA_TCP=y |
| Both | Enable both protocols | Enable both SDKs, RTCARPLAY_AUTO_CONNECT, RTCARPLAY_VIDEO and PROJECTION_RTTHREAD_AA_TCP |

For Android Auto alone set RTAA_ROOT and RTAA_MBEDTLS_SOURCE on Linux. The headless service needs only the Android Auto SDK and TLS. The Linux ALSA, MPP, touch and LVGL paths use runtime media types and the Android Auto SDK. For an installed SDK, choose an Android Auto package built with standalone TLS. On RT-Thread use the default sample entry point with MPP, H.264, display, CE, DFS, lwIP and FinSH enabled. Enable PROJECTION_RTTHREAD_AA_USB for CherryUSB AOA. Provide device credentials and trust policy under /data/androidauto. Use aa_video start IPV4 PORT or aa_video usb BUS HUB PORT, then aa_video stop. Standalone RT-Thread supports TCP and USB video. The current wireless bootstrap, sound, touch and reference launcher depend on the combined integration.

## Other receivers

Each provider owns its protocol, authentication, transport and teardown. Acquire the shared device before opening media and input. Stop callbacks and drain workers before release.

- Linux consumes additional CMake projects through PROJECTION_PROVIDER_DIRS (semicolon-separated paths). Both built-ins can be OFF. Link projection::owner directly or import it with find_package(projection-owner CONFIG REQUIRED). Use [projection_linux_acquire](include/projection/linux_owner.h) with PROJECTION_DEFAULT_DIRECTORY for the default services. Close the returned descriptor on shutdown. Use the same private directory across providers for a custom seat.
- RT-Thread adds the provider sources in the host SConscript. Use [projection_owner_acquire](include/projection/rtthread_owner.h) on a worker and check for a nonzero token. Release it once using projection_owner_release. The automatic CarPlay manager suspends discovery during this interval. The Android Auto worker uses this same API. With automatic connection disabled the host coordinates manual CarPlay sessions.

## Platform dependencies and video backends

| Code | Port requirements |
| --- | --- |
| include/projection/video.h and h264.h | Standard C types, Annex-B prefixes and first VCL slice IDR detection shared by all receivers |
| platform/*_rtthread and app/iap2_link_rtthread | RT-Thread threads, devices and clocks. Audio defaults to sound0 and dmic0. Touch uses RT_TOUCH. Protocol adapters need their SDKs |
| platform/*_lwip, *_cherryusb, *_zephyr and *_lvgl | lwIP, CherryUSB, Zephyr Classic and LVGL respectively. Check NAPT, USB configuration selection and DMA, bond storage and touch routing |
| platform/*_lubanlite | CE TRNG, PWM3 backlight, D213 GPAI keys, Realtek/AIC8800 SoftAP extensions and I²C MFi delays via aic_osal |
| platform/linux | POSIX services and IPC with optional BlueZ, libusb and ALSA. video_adapter.c manages display startup and shutdown |
| platform/artinchip/lubanlite | RT-Thread MPP, aicfb, DE vertical sync and launcher layer policy |
| platform/artinchip/luban | Linux MPP, DMA-BUF, aicfb ioctls and vertical sync. The runtime supplies geometry and the monotonic clock |

After acquiring display ownership, call [projection_video_start](include/projection/video.h). Pass one Annex-B access unit or an atomic SPS/PPS configuration to projection_video_submit. Sender and monotonic arrival timestamps use microseconds. The backend copies retained input before returning. Keep receiving after overflow or while waiting for IDR. Check projection_video_needs_keyframe for recovery and projection_video_visible for first presentation. Quiesce producers before projection_video_stop. Retain ownership and retry a failed stop so scanout buffers stay valid.

- Linux selects Luban with CARPLAY_AIC_MPP=ON. To replace it, turn this option off and set -DPROJECTION_VIDEO_SOURCE=/absolute/path/video.c. Implement the common functions and [Linux session hooks](include/projection/linux_video.h). New receivers can link projection::video in source builds. The external backend controls layers and focus. The reference launcher maps touch to an aspect-fit fullscreen viewport.
- RT-Thread defaults to Luban-Lite. With PROJECTION_EXTERNAL_VIDEO=y, implement the five video.h functions in the host SConscript for both receivers. The core handles lifecycle, observers, queue statistics and stop retries. Asynchronous renderers should call projection_video_presented after their first completed fence. With PROJECTION_VIDEO_BACKEND_OPS=y supply the [operation table](include/projection/rtthread_video.h) instead, with optional hardware counters and worker detection. External renderers own fullscreen layers. D213 Fusion uses native MPP. The board LVGL port may independently require LPKG_MPP.
- Set PROJECTION_EXTERNAL_RANDOM=y to implement [projection_random](include/projection/entropy.h) with a secure entropy source. Fill the entire buffer or return false. CherryUSB lookup checks the CHERRYUSB_ROOT environment variable, PROJECTION_CHERRYUSB_DIR and the SDK default location in order. When the default directory is absent, the host supplies include paths.
- Register suspend and resume callbacks with projection_owner_set_policy while idle. CarPlay automatic connection management installs its discovery policy at startup. A failed suspension must undo partial work. Stale tokens cannot resume discovery over another receiver.

New Linux builds can use PROJECTION_AUDIO_ALSA, PROJECTION_VIDEO_AIC_MPP, PROJECTION_USB, PROJECTION_BT_BLUEZ and PROJECTION_UI_LVGL. These take precedence over the corresponding CARPLAY_* options. Build the reference LVGL UI from the Demo root.

## Linux HMI

Install just the local IPC clients and command-line tools. Either client can be selected independently.

~~~sh
cmake -S . -B build/clients -DCARPLAY_CLIENT_ONLY=ON -DANDROID_AUTO_CLIENT_ONLY=ON
cmake --build build/clients
cmake --install build/clients --prefix "$PWD/build/prefix"
~~~

Use the prefix in CMAKE_PREFIX_PATH. Link carplay::client from find_package(carplay-client CONFIG REQUIRED) or androidauto::client from find_package(androidauto-client CONFIG REQUIRED). Open separate command and event handles. Reconnect and reclaim display ownership when the service restarts. See [CarPlay](platform/linux/carplay_client.h) and [Android Auto](platform/linux/androidauto_client.h).

The CarPlay HMI can fetch album, progress, maneuver, lane, phone UTC and GNSS information with cp_client_details when CP_CAP_DETAILS is present. Match its session to the current state. Fetch JPEG or PNG data with cp_client_cover only when artwork_revision changes. The optional CP_CAP_SIMULATION capability enables fixed points and routes for the wireless tunnel. A configured serial GNSS device takes precedence. See the [wire protocol and units](https://github.com/boa-z/luban-carplay-external/blob/main/docs/IPC.md).

## Linux services

The following source build uses sibling directories for [rt-carplay](https://github.com/boa-z/rt-carplay) at 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff and [mbedTLS](https://github.com/boa-z/mbedtls) 2.28. It builds carplayd and the projection-receiver diagnostic tool.

~~~sh
cmake -S . -B build/linux -DRTCP_ROOT="$PWD/../rt-carplay" -DRTCP_MBEDTLS_DIR="$PWD/../mbedtls" -DCARPLAY_BUILD_TESTS=ON
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
~~~

Enable PROJECTION_ANDROIDAUTO and supply RTAA_ROOT for [rt-androidauto](https://github.com/boa-z/rt-androidauto) to build androidautod. Select CARPLAY_USB, CARPLAY_BLUEZ and CARPLAY_ALSA for the device. Installed CarPlay builds require matching RTCP_ROOT internal headers. The Luban framebuffer and MPP renderer lives in platform/artinchip/luban/video.c and is compiled into the display owner by the HMI.

## Luban-Lite RT-Thread

Start from a D213 hardware profile in [luban-lite-carplay](https://github.com/boa-z/luban-lite-carplay). It supplies the wireless, USB, lwIP, audio and MPP dependencies. The tested RT-Thread protocol SDK revision is 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff.

1. Place this checkout at application/rt-thread/projection/runtime. Copy the three [example files](examples/rtthread) into application/rt-thread/projection. For a different application name, change the source path in its Kconfig.
2. Select the application in your board profile. For CarPlay enable RTCARPLAY_USB_HOST and RTCARPLAY_AUTO_CONNECT. The example runs without LVGL. Select wireless and media features for your hardware. Configure MFi and storage on the board.
3. Build from the SDK root with scons -j8. The runtime SConscript includes the protocol library once and leaves main() to the host. RTCARPLAY_DIR can override its path relative to the application directory.
4. Start the [connection manager](app/connection_manager.h) once. Read snapshots with carplay_connection_status and submit requests through the manager. The receiver worker owns the session. For manual control use [carplay_app.h](app/carplay_app.h) with automatic connection disabled.

Run host regressions with make check SDK_ROOT=/absolute/path/to/luban-lite-carplay after preparing the protocol SDK dependencies. See [NOTICE](NOTICE) and [COPYING](COPYING).
