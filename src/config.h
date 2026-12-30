#pragma once

// ===========================================================================
// 智能猫砂盆排风固件 —— 全部可配置项
// 修改本文件后重新编译并烧录即可生效。
// ===========================================================================

// ---------------------------------------------------------------------------
// 固件与网络服务
// ---------------------------------------------------------------------------
#define FW_VERSION "1.0.2"
#define HTTP_PORT 80
#define MDNS_HOSTNAME "catbox"  // 局域网访问 http://catbox.local

// ---------------------------------------------------------------------------
// Wi-Fi 账号（仅支持 2.4GHz）
// 留空 WIFI_SSID 或连接失败时会自动开启下方 AP 热点
// ---------------------------------------------------------------------------
#define WIFI_SSID "20#702_2.4G"
#define WIFI_PASSWORD "18056331291"
#define WIFI_CONNECT_TIMEOUT_MS 20000

// 固定 IP（连接路由器 Wi-Fi 时使用，1=启用，0=使用路由器 DHCP）
#define USE_STATIC_IP 1
#define STATIC_IP      192, 168, 10, 22   // 设备固定 IP
#define STATIC_GATEWAY 192, 168, 10, 1    // 路由器网关
#define STATIC_SUBNET  255, 255, 255, 0   // 子网掩码
#define STATIC_DNS     192, 168, 10, 1    // DNS

// 回退热点（AP 模式，设备自身热点，地址固定为 192.168.4.1）
#define AP_SSID "SmartCatBox-AP"
#define AP_PASSWORD "catbox1234"  // 至少 8 位
#define AP_IP      192, 168, 4, 1
#define AP_GATEWAY 192, 168, 4, 1
#define AP_SUBNET  255, 255, 255, 0

// ---------------------------------------------------------------------------
// 引脚定义（与《方案.md》一致）
// VL6180X: SCL -> GPIO0, SDA -> GPIO1
// 2N3904 基极经 1kΩ 接 GPIO2，PWM 为反相逻辑
// ---------------------------------------------------------------------------
#define PIN_SCL 0
#define PIN_SDA 1
#define PIN_FAN_PWM 2

// ---------------------------------------------------------------------------
// I2C / VL6180X
// ---------------------------------------------------------------------------
#define I2C_CLOCK_HZ 50000
#define SENSOR_TIMEOUT_MS 120
#define SENSOR_READ_ATTEMPTS 3

// ---------------------------------------------------------------------------
// 风扇 PWM（4pin 风扇标准 25kHz）
// ---------------------------------------------------------------------------
#define FAN_PWM_FREQ 25000
#define FAN_PWM_RESOLUTION 8
#define FAN_PWM_CHANNEL 0

// ---------------------------------------------------------------------------
// 默认运行参数（可通过 HTTP /api/config、/api/fan 临时修改，重启后恢复此处默认值）
// ---------------------------------------------------------------------------
#define DEFAULT_MODE "auto"          // auto / manual / off
#define DEFAULT_MANUAL_SPEED 50      // 手动模式风速 %
#define DEFAULT_LOW_SPEED 20         // 自动待机低速 %
#define DEFAULT_HIGH_SPEED 100       // 自动高速 %
#define DEFAULT_CAT_SPEED 10          // 猫在位时风速 %（0=停，可设低速）
#define DEFAULT_THRESHOLD_MM 150     // 距离阈值 mm
#define DEFAULT_LEAVE_DELAY_MS 20000   // 离开延时 15~30s
#define DEFAULT_HIGH_DURATION_MS 180000 // 高速持续 3~5min
#define DEFAULT_DEBOUNCE_MS 400      // 猫在位状态去抖
#define DEFAULT_SAMPLE_INTERVAL_MS 100 // 传感器采样周期

// 调试日志保留条数
#define LOG_CAPACITY 1000

// 遥测日志（距离/状态/风速）间隔（毫秒），0 表示禁用遥测
#define LOG_TELEMETRY_INTERVAL_MS 1000
// 启动时是否默认开启遥测日志（0=默认关闭，需在网页点击“开启遥测”；1=默认开启）
#define LOG_TELEMETRY_DEFAULT_ENABLED 0
