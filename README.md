# Intelli-Cold 智能冷库监控系统

基于 ARM Linux 开发板的冷库温湿度监控系统：开发板本地运行 LVGL 触摸屏数据面板，采集（当前为模拟）冷库数据后通过 TCP 上报给边缘网关，网关再经 MQTT 转发到华为云 IoTDA 平台；云端下发的报警阈值命令最终回传至开发板，实现"端—边—云"闭环。

## 系统架构

开发板（LVGL 面板）→ 边缘网关（华为云 AgentLite）→ 华为云 IoTDA 的端-边-云数据流

```
┌──────────────────────────┐        TCP/JSON         ┌────────────────────────────┐        MQTT/TLS         ┌──────────────────┐
│   开发板（ARM Linux）     │  192.168.173.50:60000   │  边缘网关（Linux PC）       │       ssl://...:8883     │  华为云 IoTDA     │
│  HomeKernelHub           │ ──────────────────────> │ huaweicloud-iot-device-    │ ───────────────────────> │  设备接入 / 物模型 │
│                          │                         │ quickstart（AgentLite）     │                          │                  │
│  · LVGL 800×480 数据面板  │ <────────────────────── │                            │ <─────────────────────── │  应用/控制台       │
│  · 温度/湿度/阈值/报警状态 │  {"alarm_threshold":x}  │  · TCP 服务端（收板端数据） │  命令 setAlarm_Threshold  │                  │
│  · LED / 蜂鸣器本地控制   │                         │  · 属性上报 / 命令转发       │                          │                  │
└──────────────────────────┘                         └────────────────────────────┘                          └──────────────────┘
         │
         ├── NTP（182.92.12.11:123）同步网络时间，北京时间显示
         └── 心知天气 API（api.seniverse.com）获取城市天气
```

## 功能特性

**开发板端（HomeKernelHub）**

- LVGL 数据面板：前区温度、后区温度、湿度、报警阈值、报警状态五项数据实时显示
- 中文字体支持（内置思源黑体字体文件）
- 数据每 10 秒刷新一次，并自动打包为 JSON 通过 TCP 上报
- 温度超过报警阈值时自动点亮 LED、鸣响蜂鸣器（阈值可由云端动态修改）
- 面板按钮可手动开关 LED（`/dev/Led`）与蜂鸣器（`/dev/beep`）
- NTP 网络时间同步（30 秒一次），右上角显示北京时间
- 天气信息展示：城市、天气状况、气温
- TCP 断线自动重连（发送线程 + 接收线程分离，互斥锁保护共享状态）

**边缘网关端（huaweicloud-iot-device-quickstart）**

- 作为 TCP 服务端监听开发板连接，接收并解析 JSON 数据
- 通过华为云 AgentLite SDK 将数据作为设备属性上报
- 订阅云端命令 `setAlarm_Threshold`，将阈值下发给开发板
- 预编译 MQTT 依赖库（paho-mqtt、libHWMQTT、OpenSSL）随仓库提供

## 目录结构

```
Intelli-Cold-main/
├── HomeKernelHub/                        # 开发板端工程
│   ├── main.c                            # 程序入口：LVGL/fbdev/evdev 初始化与主循环
│   ├── Makefile                          # arm-linux-gcc 交叉编译脚本
│   ├── lv_conf.h                         # LVGL 配置（颜色深度、字体、组件等）
│   ├── lv_drv_conf.h                     # 驱动配置（fbdev 路径、触摸设备与校准参数）
│   ├── lvgl/                             # LVGL 图形库源码
│   ├── lv_drivers/                       # fbdev / evdev 等驱动
│   ├── test/                             # 业务模块
│   │   ├── cold_storage_ui.c/.h          # 冷库数据面板与 JSON 打包
│   │   ├── tcp_client.c/.h               # TCP 客户端（上报/接收/重连）
│   │   ├── ntp_client.c/.h               # NTP 时间查询
│   │   ├── ntp_time_thread.c/.h          # NTP 同步线程与时间显示定时器
│   │   ├── forecast.c/.h                 # 心知天气 HTTP 请求与解析
│   │   ├── led_test.c/.h                 # LED 驱动调用
│   │   ├── buz_test.c/.h                 # 蜂鸣器驱动调用
│   │   ├── cJSON.c/.h                    # JSON 解析库
│   │   ├── common.h / wrap.c             # 套接字封装
│   │   └── lv_font_source_han_sans_bold_20.c  # 中文字体
│   └── picture/                          # UI 效果参考图
│
├── huaweicloud-iot-device-quickstart/    # 边缘网关（华为云 IoT 接入）
│   ├── AgentLiteDemo.c                   # 主程序：TCP 服务端 + 云端上报/命令转发
│   ├── ClientConf.json                   # 设备接入信息
│   ├── include/                          # AgentLite SDK 头文件
│   ├── lib/                              # AgentLite / MQTT 预编译库
│   ├── Makefile
│   └── start.sh                          # 一键编译并运行
└── README.md
```

## 运行环境

| 端 | 依赖 |
| --- | --- |
| 开发板端 | ARM Linux 开发板（800×480 framebuffer）、`arm-linux-gcc`、`make`；内核已提供 `/dev/fb0`、`/dev/input/event0`、`/dev/Led`、`/dev/beep` |
| 边缘网关 | x86_64 Linux、`gcc`、`make`；能访问华为云 IoTDA（8883/TLS） |

> 开发板端需要与网关处于同一网段，且开发板能访问 NTP 服务器与外网（用于天气查询）。

## 快速开始

### 1. 开发板端

修改需要适配的参数（详见下方"可配置项"），然后在 `HomeKernelHub` 目录下编译：

```bash
cd HomeKernelHub
make            # 生成可执行文件 demo
make clean      # 清理编译产物
```

将 `demo` 拷贝到开发板运行：

```bash
./demo
```

程序启动后会初始化 framebuffer 与触摸设备，创建冷库数据面板，并启动 TCP、NTP、天气等业务线程。

### 2. 边缘网关端

确认 `ClientConf.json` 中的设备信息与华为云 IoTDA 控制台一致：

```json
{
  "deviceId": "your_device_id",
  "secret": "your_device_secret",
  "serverUri": "ssl://xxxx.st1.iotda-device.cn-south-1.myhuaweicloud.com:8883"
}
```

编译并运行（`start.sh` 会设置动态库搜索路径）：

```bash
cd huaweicloud-iot-device-quickstart
./start.sh
```

或手动执行：

```bash
cd huaweicloud-iot-device-quickstart
make
export LD_LIBRARY_PATH=./lib/
./MQTT_Demo.o
```

网关启动后会：连接华为云 → 在 `192.168.173.50:60000` 启动 TCP 服务 → 等待开发板接入。

## 通信协议

### 开发板上报（开发板 → 网关，JSON + `\n`，每 10 秒）

```json
{
  "front_temperature": -12.3,
  "rear_temperature": -10.8,
  "humidity": 68.5,
  "alarm_threshold": -15.0,
  "alarm_status": false
}
```

网关收到后组装同名属性上报到华为云；`alarm_status` 在云端为布尔类型。

### 阈值下发（云端 → 网关 → 开发板）

云端命令：`setAlarm_Threshold`，参数 `alarm_threshold`（数值）。网关将其精简后转发给开发板：

```json
{"alarm_threshold": -13}
```

开发板解析该字段后立即更新阈值，并重新判定报警状态（温度超过阈值则打开 LED 与蜂鸣器）。

## 可配置项

| 位置 | 配置项 | 说明 |
| --- | --- | --- |
| `HomeKernelHub/test/tcp_client.c` | `TCP_SERVER_IP` / `TCP_SERVER_PORT` | 网关 IP 与端口，默认 `192.168.173.50:60000` |
| `HomeKernelHub/test/ntp_time_thread.c` | `get_ntp_time("182.92.12.11")` | NTP 服务器地址 |
| `HomeKernelHub/test/forecast.c` | `key` / `city` | 心知天气 API Key 与查询城市 |
| `HomeKernelHub/lv_drv_conf.h` | `EVDEV_NAME`、`EVDEV_HOR_MAX`、`EVDEV_VER_MAX` | 触摸设备节点与校准参数 |
| `HomeKernelHub/main.c` | `hor_res` / `ver_res`、`DISP_BUF_SIZE` | 屏幕分辨率与绘图缓冲区大小 |
| `huaweicloud-iot-device-quickstart/AgentLiteDemo.c` | `SERVER_IP` / `SERVER_PORT` | 网关监听地址（需与开发板目标地址一致） |
| `huaweicloud-iot-device-quickstart/AgentLiteDemo.c` | `username_` / `password_` | 设备 ID 与密钥（备用配置方式） |
| `huaweicloud-iot-device-quickstart/ClientConf.json` | `deviceId` / `secret` / `serverUri` | 华为云设备接入信息 |

## 注意事项

- 当前温湿度数据由 `cold_storage_ui.c` 中的 `refresh_simulated_values()` 随机生成（温度 -18~-8 ℃，湿度 55%~90%），接入真实传感器时替换该函数的数据来源即可。
- `lv_drv_conf.h` 中触摸坐标校准范围默认按 `1024×600` 配置，实际部署请用 `evtest` 获取触摸屏范围后修改，否则点击位置会偏移。
- 仓库中的天气 API Key、设备密钥等均为演示配置，正式使用请替换为自己的凭据，避免泄露。
- 网关的预编译库为 x86_64 版本，不能在 ARM 开发板上直接运行；网关程序需在 PC/服务器端运行。
- 开发板端访问 `/dev/Led`、`/dev/beep`、`/dev/fb0` 需要 root 权限或相应设备权限。

## 许可证

`HomeKernelHub/lvgl`、`lv_drivers` 遵循其原有 LVGL 开源许可证（见对应目录），其余代码仅用于学习与演示。
