# SmartCatBox

智能猫砂盆排风方案，包含硬件方案文档与 ESP32-C3 固件。

- 硬件方案：[`方案.md`](方案.md)
- 固件源码：`src/`
- 固件构建与使用说明：[`固件说明.md`](固件说明.md)

## 快速开始

1. 用 VSCode 打开本目录，并安装 **PlatformIO IDE** 扩展。
2. 打开 `src/config.h`，填写 Wi-Fi 名称 `WIFI_SSID` 和密码 `WIFI_PASSWORD`，
   并确认固定 IP（默认 `192.168.10.30`，网关 `192.168.10.1`）与路由器网段一致。
3. 连接 ESP32-C3 SuperMini（USB 数据线），点击底部状态栏的 **Upload** 烧录。
4. 启动后访问 `http://192.168.10.30`、`http://catbox.local` 或串口打印的局域网 IP。
5. 如果 Wi-Fi 留空或连接失败，会自动开启热点 `SmartCatBox-AP`（密码 `catbox1234`），
   连接后访问 <http://192.168.4.1>。

详细配置项见 [`src/config.h`](src/config.h)。
