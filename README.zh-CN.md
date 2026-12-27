[English](README.md) | [简体中文](README.zh-CN.md)

# rt-projection-runtime

提供 Linux 投屏服务、HMI 客户端和 D213 Luban-Lite RT-Thread 适配。自有应用可以直接依赖本仓库。[参考界面](https://github.com/boa-z/rt-carplay-demo)与协议 SDK 各自独立维护。

## 协议选择

| 组合 | Linux CMake | Luban-Lite Kconfig |
| --- | --- | --- |
| CarPlay | PROJECTION_CARPLAY=ON，PROJECTION_ANDROIDAUTO=OFF | PROJECTION_CARPLAY=y，PROJECTION_RTTHREAD_AA_TCP=n |
| Android Auto | PROJECTION_CARPLAY=OFF，PROJECTION_ANDROIDAUTO=ON | PROJECTION_CARPLAY=n，LPKG_USING_RT_ANDROIDAUTO=y，PROJECTION_RTTHREAD_AA_TCP=y |
| 双协议 | 两个协议同时开启 | 启用两个 SDK、RTCARPLAY_AUTO_CONNECT、RTCARPLAY_VIDEO 和 PROJECTION_RTTHREAD_AA_TCP |

Linux 单独使用 Android Auto 时指定 RTAA_ROOT 和 RTAA_MBEDTLS_SOURCE。无界面服务只依赖 Android Auto SDK 和 TLS。Linux 的 ALSA、MPP、触摸和 LVGL 使用 Runtime 媒体类型及 Android Auto SDK。使用已安装的 SDK 时，选择独立链接 TLS 的 Android Auto 包。RT-Thread 默认示例需启用 MPP、H.264、显示、CE、DFS、lwIP、FinSH，使用 CherryUSB AOA 时再启用 PROJECTION_RTTHREAD_AA_USB。将设备凭据和信任策略放入 /data/androidauto。使用 aa_video start IPV4 PORT 或 aa_video usb BUS HUB PORT 启动，使用 aa_video stop 停止。RT-Thread 独立模式支持 TCP 和 USB 视频。当前无线引导、音频、触摸和参考启动器依赖双协议集成。

## 其他互联与投屏协议

各接收器自行管理协议、认证、传输及退出流程。打开媒体和输入设备前先申请使用权，停止回调并等待工作线程退出后释放。

- Linux 通过 PROJECTION_PROVIDER_DIRS 指定额外的 CMake 项目目录，多个路径用分号分隔。可以关闭两个内置协议。直接链接 projection::owner 或通过 find_package(projection-owner CONFIG REQUIRED) 导入。调用 [projection_linux_acquire](include/projection/linux_owner.h) 并传入 PROJECTION_DEFAULT_DIRECTORY，与默认服务互斥。退出时关闭返回的文件描述符。自定义座舱中各服务应使用相同的私有目录。
- RT-Thread 在应用 SConscript 加入新协议的源文件。工作线程调用 [projection_owner_acquire](include/projection/rtthread_owner.h)，取得非零令牌后开始使用，结束时调用 projection_owner_release 归还令牌。期间 CarPlay 自动连接管理器暂停发现。Android Auto 工作线程也使用此接口。关闭自动连接后，应用自行协调手动启动的 CarPlay 会话。

## 平台依赖与视频后端

| 代码 | 移植时需要提供的能力 |
| --- | --- |
| include/projection/video.h、h264.h | 标准 C 类型、Annex-B 起始码和首个 VCL 切片的 IDR 判断。CarPlay、Android Auto 和自定义接收器共用 |
| platform/*_rtthread、app/iap2_link_rtthread | RT-Thread 线程、设备和时钟。音频默认 sound0、dmic0，触摸使用 RT_TOUCH。协议适配仍需相应 SDK |
| platform/*_lwip、*_cherryusb、*_zephyr、*_lvgl | 分别依赖 lwIP、CherryUSB、Zephyr Classic 和 LVGL。移植时核对 NAPT、USB 选配与 DMA、蓝牙持久化和触摸路由 |
| platform/*_lubanlite | CE TRNG、PWM3 背光、D213 GPAI 按键、Realtek/AIC8800 的 SoftAP 扩展，以及使用 aic_osal 延时的 I²C MFi 适配 |
| platform/linux | POSIX 服务与 IPC，按需使用 BlueZ、libusb、ALSA。video_adapter.c 管理显示启停 |
| platform/artinchip/lubanlite | RT-Thread 上的 MPP、aicfb、DE 垂直同步及启动器图层策略 |
| platform/artinchip/luban | Linux MPP、DMA-BUF、aicfb ioctl 和垂直同步。由 Runtime 提供布局和单调时钟 |

接收器取得显示权后调用 [projection_video_start](include/projection/video.h)，向 projection_video_submit 传入完整 Annex-B 访问单元或成组的 SPS/PPS。发送时间和本地到达时间均用微秒，后端在返回前复制需要保留的数据。等待 IDR 或队列溢出时继续接收，按 projection_video_needs_keyframe 请求恢复。以 projection_video_visible 判断首帧显示。停止生产后调用 projection_video_stop，失败时保留所有权并重试，避免提前回收显示中的帧。

- Linux 使用 CARPLAY_AIC_MPP=ON 选择 Luban。替换时关闭该开关并设置 -DPROJECTION_VIDEO_SOURCE=/absolute/path/video.c，实现公共接口和 [Linux 会话接口](include/projection/linux_video.h)。新协议可在源码构建中链接 projection::video。外部后端自行管理图层和焦点，参考启动器按全屏等比缩放映射触摸。
- RT-Thread 默认使用 Luban-Lite。设置 PROJECTION_EXTERNAL_VIDEO=y，在宿主 SConscript 中实现 video.h 的五个函数，即可供两个协议使用。公共层管理启停、观察者、队列统计和失败重试。异步后端应在首帧锁存后调用 projection_video_presented。设置 PROJECTION_VIDEO_BACKEND_OPS=y 时改为提供 [操作表](include/projection/rtthread_video.h)，可选实现硬件计数器和工作线程识别。外部后端负责全屏图层，D213 的 Fusion 模式使用原生 MPP 后端。板级 LVGL 驱动可能单独需要 LPKG_MPP。
- 使用 PROJECTION_EXTERNAL_RANDOM=y 时，宿主实现 [projection_random](include/projection/entropy.h)，以安全熵源完整填充缓冲区，失败返回 false。CherryUSB 路径优先级依次是 CHERRYUSB_ROOT 环境变量、PROJECTION_CHERRYUSB_DIR、SDK 默认路径。缺省目录不存在时使用宿主的头文件搜索路径。
- 宿主可以在资源空闲时调用 projection_owner_set_policy 注册暂停与恢复回调。CarPlay 自动连接管理器在启动时注册发现策略，暂停失败时由回调回滚已做的操作。旧令牌无法恢复其他接收器占用的会话。

Linux 新项目可使用 PROJECTION_AUDIO_ALSA、PROJECTION_VIDEO_AIC_MPP、PROJECTION_USB、PROJECTION_BT_BLUEZ 和 PROJECTION_UI_LVGL。它们优先于对应的 CARPLAY_* 开关。LVGL 参考界面从 Demo 根目录构建。

## Linux HMI

仅构建 IPC 客户端和命令行工具时，可单独选择任一协议。

~~~sh
cmake -S . -B build/clients -DCARPLAY_CLIENT_ONLY=ON -DANDROID_AUTO_CLIENT_ONLY=ON
cmake --build build/clients
cmake --install build/clients --prefix "$PWD/build/prefix"
~~~

将安装目录加入 CMAKE_PREFIX_PATH。用 find_package(carplay-client CONFIG REQUIRED) 导入 carplay::client，或用 find_package(androidauto-client CONFIG REQUIRED) 导入 androidauto::client。命令和事件使用独立连接，服务重启后重新连接并申请显示权。接口见 [CarPlay](platform/linux/carplay_client.h) 和 [Android Auto](platform/linux/androidauto_client.h)。

主 HMI 在 CP_CAP_DETAILS 可用时调用 cp_client_details，读取专辑、进度、转向、车道、手机 UTC 和 GNSS 状态。先匹配当前会话，再在 artwork_revision 变化时通过 cp_client_cover 取 JPEG 或 PNG。CP_CAP_SIMULATION 用于无线定位测试，配置串口 GNSS 时由串口提供数据。字段与单位见 [IPC 指南](https://github.com/boa-z/luban-carplay-external/blob/main/docs/IPC.md)。

## Linux 服务

将 [rt-carplay](https://github.com/boa-z/rt-carplay) 的 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff 与 [mbedTLS](https://github.com/boa-z/mbedtls) 2.28 放在本仓库同级目录。以下命令生成 carplayd 与前台诊断程序 projection-receiver。

~~~sh
cmake -S . -B build/linux -DRTCP_ROOT="$PWD/../rt-carplay" -DRTCP_MBEDTLS_DIR="$PWD/../mbedtls" -DCARPLAY_BUILD_TESTS=ON
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
~~~

启用 PROJECTION_ANDROIDAUTO 并设置 [rt-androidauto](https://github.com/boa-z/rt-androidauto) 的 RTAA_ROOT 可构建 androidautod。按设备选择 CARPLAY_USB、CARPLAY_BLUEZ 和 CARPLAY_ALSA。使用已安装的 CarPlay SDK 时需要匹配的 RTCP_ROOT 内部头文件。Luban 的 framebuffer 和 MPP 后端位于 platform/artinchip/luban/video.c，由 HMI 编入显示模块。

## Luban-Lite RT-Thread

从 [luban-lite-carplay](https://github.com/boa-z/luban-lite-carplay) 的 D213 板级配置开始，复用无线、USB、lwIP、音频和 MPP 依赖。交叉编译所用的协议库版本为 61ddfd20dd9a95afeba6ebe4d8bedcf29a8c7bff。

1. 将本仓库放在 application/rt-thread/projection/runtime，将[示例](examples/rtthread)的三个文件复制到 application/rt-thread/projection。使用其他应用名时修改应用 Kconfig 中的 source 路径。
2. 在板级配置选择新应用，使用 CarPlay 时启用 RTCARPLAY_USB_HOST 和 RTCARPLAY_AUTO_CONNECT。示例支持关闭 LVGL。按板卡选择无线及音视频能力，配置 MFi 与持久化存储。
3. 在 SDK 根目录执行 scons -j8。运行时 SConscript 会加载一次协议库，应用提供 main()。RTCARPLAY_DIR 可指定相对应用目录的协议库路径。
4. 启动一次[连接管理器](app/connection_manager.h)，通过 carplay_connection_status 读取快照并通过管理器提交请求。会话由 Receiver 线程持有。手动管理时关闭自动连接，使用 [carplay_app.h](app/carplay_app.h)。

准备协议库依赖后，运行 make check SDK_ROOT=/absolute/path/to/luban-lite-carplay 执行主机回归。授权信息见 [NOTICE](NOTICE) 和 [COPYING](COPYING)。
