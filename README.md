# rt-projection-runtime

[简体中文](README.zh-CN.md)

Run CarPlay and Android Auto receivers on Linux or integrate the D213 Luban-Lite RT-Thread backends into your own application. The [reference HMI](https://github.com/boa-z/rt-carplay-demo) consumes this repository. The protocol SDKs remain separate dependencies.

## Linux HMI

Install just the local IPC clients and command-line tools. Either client can be selected independently.

~~~sh
cmake -S . -B build/clients -DCARPLAY_CLIENT_ONLY=ON -DANDROID_AUTO_CLIENT_ONLY=ON
cmake --build build/clients
cmake --install build/clients --prefix "$PWD/build/prefix"
~~~

Use the prefix in CMAKE_PREFIX_PATH. Link carplay::client from find_package(carplay-client CONFIG REQUIRED) or androidauto::client from find_package(androidauto-client CONFIG REQUIRED). Open separate command and event handles. Reconnect and reclaim display ownership when the service restarts. See [CarPlay](platform/linux/carplay_client.h) and [Android Auto](platform/linux/androidauto_client.h).

## Linux services

The following source build uses sibling directories for [rt-carplay](https://github.com/boa-z/rt-carplay) at 97f017313c6fa0b29e4234d8fb4a9211d5eade08 and [mbedTLS](https://github.com/boa-z/mbedtls) 2.28. It builds carplayd and the projection-receiver diagnostic tool.

~~~sh
cmake -S . -B build/linux -DRTCP_ROOT="$PWD/../rt-carplay" -DRTCP_MBEDTLS_DIR="$PWD/../mbedtls" -DCARPLAY_BUILD_TESTS=ON
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
~~~

Enable PROJECTION_ANDROIDAUTO and supply RTAA_ROOT for [rt-androidauto](https://github.com/boa-z/rt-androidauto) to build androidautod. Select CARPLAY_USB, CARPLAY_BLUEZ and CARPLAY_ALSA for the device. PROJECTION_INSTALLED_SDK still needs matching RTCP_ROOT internal headers. The Luban framebuffer and MPP renderer lives in platform/linux/video.c and is compiled into the display owner by the HMI.

## Luban-Lite RT-Thread

Start from a D213 hardware profile in [luban-lite-carplay](https://github.com/boa-z/luban-lite-carplay). It supplies the wireless, USB, lwIP, audio and MPP dependencies. The tested RT-Thread protocol SDK revision is 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff.

1. Place this checkout at application/rt-thread/projection/runtime. Copy the three [example files](examples/rtthread) into application/rt-thread/projection. For a different application name, change the source path in its Kconfig.
2. Select the application in your board profile. Enable RTCARPLAY_USB_HOST and RTCARPLAY_AUTO_CONNECT. The example runs without LVGL. Select wireless and media features for your hardware. Configure MFi and storage on the board.
3. Build from the SDK root with scons -j8. The runtime SConscript includes the protocol library once and leaves main() to the host. RTCARPLAY_DIR can override its path relative to the application directory.
4. Start the [connection manager](app/connection_manager.h) once. Read snapshots with carplay_connection_status and submit requests through the manager. The receiver worker owns the session. For manual control use [carplay_app.h](app/carplay_app.h) with automatic connection disabled.

Run host regressions with make check SDK_ROOT=/absolute/path/to/luban-lite-carplay after preparing the protocol SDK dependencies. See [NOTICE](NOTICE) and [COPYING](COPYING).
