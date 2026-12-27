# rt-projection-runtime

[English](README.md)

提供 Linux 投屏服务、HMI 客户端和 D213 Luban-Lite RT-Thread 适配。自有应用可以直接依赖本仓库。[参考界面](https://github.com/boa-z/rt-carplay-demo)与协议 SDK 各自独立维护。

## 协议选择

| 组合 | Linux CMake | Luban-Lite Kconfig |
| --- | --- | --- |
| CarPlay | PROJECTION_CARPLAY=ON，PROJECTION_ANDROIDAUTO=OFF | PROJECTION_CARPLAY=y，PROJECTION_RTTHREAD_AA_TCP=n |
| Android Auto | PROJECTION_CARPLAY=OFF，PROJECTION_ANDROIDAUTO=ON | PROJECTION_CARPLAY=n，LPKG_USING_RT_ANDROIDAUTO=y，PROJECTION_RTTHREAD_AA_TCP=y |
| 双协议 | 两个协议同时开启 | 启用两个 SDK、RTCARPLAY_AUTO_CONNECT、RTCARPLAY_VIDEO 和 PROJECTION_RTTHREAD_AA_TCP |

Linux 单独使用 Android Auto 时指定 RTAA_ROOT 和 RTAA_MBEDTLS_SOURCE。无界面服务只依赖 Android Auto SDK 和 TLS。本地 ALSA、MPP 和 LVGL 后端复用 RTCP_ROOT 中的媒体代码。RT-Thread 示例需启用 MPP、H.264、显示、CE、DFS、lwIP、FinSH，使用 CherryUSB AOA 时再启用 PROJECTION_RTTHREAD_AA_USB。将设备凭据和信任策略放入 /data/androidauto。使用 aa_video start IPV4 PORT 或 aa_video usb BUS HUB PORT 启动，使用 aa_video stop 停止。RT-Thread 独立模式支持 TCP 和 USB 视频。当前无线引导、音频、触摸和参考启动器依赖双协议集成。

## 其他互联与投屏协议

各接收器自行管理协议、认证、传输及退出流程。打开媒体和输入设备前先申请使用权，停止回调并等待工作线程退出后释放。

- Linux 通过 PROJECTION_PROVIDER_DIRS 指定额外的 CMake 项目目录，多个路径用分号分隔。可以关闭两个内置协议。直接链接 projection::owner 或通过 find_package(projection-owner CONFIG REQUIRED) 导入。调用 [projection_linux_acquire](include/projection/linux_owner.h) 并传入 PROJECTION_DEFAULT_DIRECTORY，与默认服务互斥。退出时关闭返回的文件描述符。自定义座舱中各服务应使用相同的私有目录。
- RT-Thread 在应用 SConscript 加入新协议的源文件。工作线程调用 [projection_owner_acquire](include/projection/rtthread_owner.h)，取得非零令牌后开始使用，结束时调用 projection_owner_release 归还令牌。期间 CarPlay 自动连接管理器暂停发现。Android Auto 工作线程也使用此接口。关闭自动连接后，应用自行协调手动启动的 CarPlay 会话。

## Linux HMI

仅构建 IPC 客户端和命令行工具时，可单独选择任一协议。

~~~sh
cmake -S . -B build/clients -DCARPLAY_CLIENT_ONLY=ON -DANDROID_AUTO_CLIENT_ONLY=ON
cmake --build build/clients
cmake --install build/clients --prefix "$PWD/build/prefix"
~~~

将安装目录加入 CMAKE_PREFIX_PATH。用 find_package(carplay-client CONFIG REQUIRED) 导入 carplay::client，或用 find_package(androidauto-client CONFIG REQUIRED) 导入 androidauto::client。命令和事件使用独立连接，服务重启后重新连接并申请显示权。接口见 [CarPlay](platform/linux/carplay_client.h) 和 [Android Auto](platform/linux/androidauto_client.h)。

## Linux 服务

将 [rt-carplay](https://github.com/boa-z/rt-carplay) 的 97f017313c6fa0b29e4234d8fb4a9211d5eade08 与 [mbedTLS](https://github.com/boa-z/mbedtls) 2.28 放在本仓库同级目录。以下命令生成 carplayd 与前台诊断程序 projection-receiver。

~~~sh
cmake -S . -B build/linux -DRTCP_ROOT="$PWD/../rt-carplay" -DRTCP_MBEDTLS_DIR="$PWD/../mbedtls" -DCARPLAY_BUILD_TESTS=ON
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
~~~

启用 PROJECTION_ANDROIDAUTO 并设置 [rt-androidauto](https://github.com/boa-z/rt-androidauto) 的 RTAA_ROOT 可构建 androidautod。按设备选择 CARPLAY_USB、CARPLAY_BLUEZ 和 CARPLAY_ALSA。启用 PROJECTION_INSTALLED_SDK 时仍需匹配的 RTCP_ROOT 内部头文件。Luban 的 framebuffer 和 MPP 后端位于 platform/linux/video.c，由 HMI 编入显示模块。

## Luban-Lite RT-Thread

从 [luban-lite-carplay](https://github.com/boa-z/luban-lite-carplay) 的 D213 板级配置开始，复用无线、USB、lwIP、音频和 MPP 依赖。交叉编译所用的协议库版本为 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff。

1. 将本仓库放在 application/rt-thread/projection/runtime，将[示例](examples/rtthread)的三个文件复制到 application/rt-thread/projection。使用其他应用名时修改应用 Kconfig 中的 source 路径。
2. 在板级配置选择新应用，使用 CarPlay 时启用 RTCARPLAY_USB_HOST 和 RTCARPLAY_AUTO_CONNECT。示例支持关闭 LVGL。按板卡选择无线及音视频能力，配置 MFi 与持久化存储。
3. 在 SDK 根目录执行 scons -j8。运行时 SConscript 会加载一次协议库，应用提供 main()。RTCARPLAY_DIR 可指定相对应用目录的协议库路径。
4. 启动一次[连接管理器](app/connection_manager.h)，通过 carplay_connection_status 读取快照并通过管理器提交请求。会话由 Receiver 线程持有。手动管理时关闭自动连接，使用 [carplay_app.h](app/carplay_app.h)。

准备协议库依赖后，运行 make check SDK_ROOT=/absolute/path/to/luban-lite-carplay 执行主机回归。授权信息见 [NOTICE](NOTICE) 和 [COPYING](COPYING)。
