# InkSight ESP8266 三色屏试验移植版 0.1.5

这是本 fork 保存的 ESP8266 独立固件工程，路径为 `firmware/esp8266/`。以下命令均在本目录执行；从仓库根目录也可运行 `pio run -d firmware/esp8266`。ESP32 工程仍使用原来的 `firmware/platformio.ini`。

研究结论、平台差异和复用建议见 [ESP8266 移植记录](../../docs/esp8266-port.md)。历史实机测试日期为 2026-11-03～04；2026-11-30 入库时重新验证构建与桌面测试，没有连接设备重新烧录。

适用硬件：ESP8266、4MB Flash、板载 USB 转串口与墨水屏驱动电路、400×300 的 4.2 寸 UC/WFT042 三色屏。以原项目 `wft0cz15_bwr` 的初始化和全刷时序为基础。

**已在 ESP8266 / 4MB 开发板上验证三色显示、配网、官网 HTTPS 取图和 LittleFS 分行全刷。** 屏幕排线方向调整后恢复响应，红色平面已按实物改为低有效。详见 `VALIDATION.md` 和 `hardware-test/STATUS.md`。此文件夹是一个可单独构建的固件工程；不需要替换原仓库的 ESP32 源码，也不需要修改后端。文档与日志中 COM5 是串口占位名称，使用时请替换为自己的端口。

## 1. 直接烧录

- 预编译文件：`bin/inksight-esp8266-wft-bwr-0.1.5.bin`
- 芯片：ESP8266；Flash：4MB；模式：DIO；Flash 时钟：40MHz。
- **烧录地址为 `0x00000`。这是 ESP8266 带 eboot 的完整应用镜像，不使用 ESP32 的 `0x10000` 地址。**
- 串口波特率：115200。无需额外刷入 bootloader、分区表或 LittleFS 镜像。

有 PlatformIO 的 Windows 电脑，在本目录执行（替换 COM5）：

```powershell
.\tools\flash.ps1 -Port COM5
```

脚本优先使用本机 PlatformIO 的 Python 和 esptool；否则使用 `python -m esptool`。也可自行安装 esptool 后执行：

```powershell
python -m pip install "esptool<5"
python -m esptool --chip esp8266 --port COM5 --baud 115200 write_flash --flash_mode dio --flash_freq 40m --flash_size 4MB 0x0 bin/inksight-esp8266-wft-bwr-0.1.5.bin
```

烧录前关闭占用串口的监视器。如果一体板没有自动下载功能，使用板上 BOOT/FLASH 和 RESET 进入下载模式。该脚本不会执行全片擦除。LittleFS 首次挂载失败会格式化其约 1MB 文件系统区域；升级本移植版通常会保留已有的配置文件和缓存。

## 2. 已固定的引脚

| 信号 | GPIO |
|---|---:|
| SCL / SCK | 14 |
| SDI / MOSI | 13 |
| RES / RST | 2 |
| DC | 4 |
| CS | 15 |
| BUSY | 5 |

SCL 在此表示 SPI 时钟；不是 I²C。使用 2MHz 硬件 SPI，不需要 MISO。GPIO2 和 GPIO15 同时是启动配置脚，需要板载电路维持正常启动电平。

## 3. 推荐试机顺序

1. 烧录后，打开 **115200、8N1** 串口。ESP8266 ROM 开机时的 74880 波特率输出可能显示乱码，随后固件日志应正常。
2. 发送小写 **`t`**（可带回车）。不需要配网，就会进行三色全刷。正常图案应为 **左黑、中白、右红**，左上黑块内有一个白色小方块。测试图会保留至手动刷新、有效远程刷新或重启。
3. 首次启动会创建 **`InkSight-xxxx`** 热点。手机连接后访问 **http://192.168.4.1/**，填写 Wi-Fi 和服务器地址。
4. 可选官方服务 `https://web.inksight.site`，或你自己的后端，如 `http://192.168.1.10:8080`。服务器地址不附加 `/api` 或 `/config`，并填写不需要重定向的最终地址。
5. 保存后会显示配对码并重启。使用原项目网页完成绑定、选择模式。固件会注册设备 token 和配对码；未绑定时兼容后端返回的黑白 BMP 提示图。
6. 发送 **`r`** 立即取图并强制显示；发送 **`n`** 请求下一模式。观察 `[IMAGE]`、`[EPD]` 和 `[MEM]` 日志。

已有配置时，发送 **`p`** 可重新进入配网。没有为开发板假设额外按键引脚。配网状态会一直保留到保存并重启。

| 串口命令 | 功能 |
|---|---|
| `t` | 离线黑／白／红测试图 |
| `d` | 暂停／恢复后台联网（用于诊断） |
| `s` / `h` | 暂停后台并使用软件 SPI／硬件 SPI 执行三色测试 |
| `f <图像URL>` 加回车 | 临时下载、校验和显示测试图；不发送设备 token，不更改官网配置或缓存；`d` 恢复后台 |
| `r` | 立即下载并强制显示 |
| `n` | 请求下一模式 |
| `c` | 显示本地已缓存图像 |
| `p` | 打开配网热点 |
| `i` 或 `?` | 输出版本、引脚、MAC、服务器和内存信息 |

如果上电后屏幕显示的是旧图，这是墨水屏的正常保留效果；固件不会在启动时先清屏。

## 4. 首版功能与限制

支持：多 Wi-Fi 配网、配置持久化、设备 token、配对码、HTTP/HTTPS 下载、1/8/24 位无压缩 BMP、原始 2bpp 三色图、全刷、定时刷新、状态查询完成后间隔 2 秒轮询远程刷新（复用 HTTPS 连接）、心跳、掉线重连、下载失败重试、图像去重。

- **ESP8266 始终运行，不进入深睡或轻睡。** 刷新间隔仍使用后端 `X-Refresh-Minutes`，范围 10～1440 分钟，默认 60 分钟。源码中的 `cfgSleepMin` 只是兼容上游命名，实际仅表示刷新间隔。
- 屏幕每次刷新后会关闭其高压电源，这是原 WFT 驱动行为，不是让 ESP8266 睡眠。
- 本版没有移植语音、音频、词汇复习专用交互、专注提醒专用通道、远程 OTA、原官网刷机固件列表集成、板载 LED 或按键功能。网页的模式内容由后端正常渲染；设备端新增的特殊交互不在首版范围内。
- 本板仅用 USB 供电，没有电池和充放电电路；配网页电量固定为 100%，固件向取图接口和心跳发送 4.20V 作为满电显示值，不读取 ADC。此值不是实际供电电压；屏幕电池图标由云端渲染，整图缓存可能暂时保留旧图标，设备不覆盖图像像素。
- 不使用黑白局刷逻辑；三色屏只全刷。连续刷新速度受屏幕自身时序限制。`t` / `r` / `n` 是调试命令，应等上一轮刷新完成后再发送。
- HTTPS 保留证书及主机名验证，根证书包含 ISRG X1/X2，不使用 `setInsecure()`。自建私有 CA 或其他证书链，需要在 `src8266/certs.h` 追加相应 PEM 根证书并重新编译。
- HTTPS 首次使用需 NTP 对时；失败会等待重试。HTTP 访问局域网测试后端不需要 NTP。
- 不自动跟随 HTTP 重定向，避免把设备 token 发往其他域名。遇到 301/302 应修改为后端最终地址。

## 5. 内存与文件设计

```text
HTTP(S) → /incoming.img → 校验完整性和格式
                         ↓
                   原子替换 /frame.img
                         ↓  网络对象已释放
               分行解码 → 黑色平面 → 红色平面 → 全刷
```

没有 `imgBuf`、`colorBuf` 或两份整帧色平面。400×300 原始 2bpp 图像占文件空间 30,000 字节。分行解码最大输入缓冲为 1,200 字节，另有两份各 50 字节的输出行和少量元数据；不和 TLS 连接同时使用。

文件系统位于 4MB Flash 的约 1MB 区域，应用链接上限为 1,044,464 字节，首版未启用 OTA。约 2MB 空间由当前标准链接布局留空，不等于全部 4MB 都可放应用。

下载支持 Content-Length 和 HTTP chunked 传输，所有响应均有限长。仅接收 BMP 或原始位图内容类型；截断、超长、格式错误和 HTML 错误页不会替换已缓存的完整文件。完整文件通过校验后才原子重命名，不会先删除旧图。重启会删除未完成的 incoming 文件。与已缓存文件一致时跳过物理刷新；串口 `r` 仍会强制显示。

每次下载仍会写一次临时文件；图像去重减少的是刷屏次数，不保证免除临时文件写入。常驻状态的轮询与心跳不会每次写配置。

静态占用和测试结果见 `VALIDATION.md`。编译器报告的 RAM 不包含动态 Wi-Fi/TLS 堆内存。实机试用时需要检查下载前、TLS 释放后与刷新后的 `[MEM] heap/maxblock/fragmentation` 是否稳定。

## 6. 用本地假后端隔离硬件与云端问题

这只是台架测试服务，不连接官方账号或 AI 服务。电脑与设备需在同一局域网。

```powershell
python tools/mock_backend.py --host 0.0.0.0 --port 8080
```

配网时将服务器填为 `http://电脑局域网IP:8080`。不要填 `localhost`。操作系统防火墙需允许设备访问该端口。台架服务不做认证，只在可信局域网使用，结束后 Ctrl+C 停止。

电脑浏览器访问 `http://电脑IP:8080/` 选择响应模式，然后等待设备轮询或发送 `r`：

| 模式 | 应观察到的结果 |
|---|---|
| `raw` | 左黑／中白／右红，左上白色标记 |
| `bmp` | 黑白棋盘，无红色 |
| `chunked` | 与 raw 相同，chunked 分块不应导致花屏 |
| `truncated` | 报下载失败，已有画面和缓存保留 |
| `html` | 拒绝错误的内容类型 |
| `oversize` | 拒绝超出容量的响应 |

COM5 已通过 raw / chunked 下载、LittleFS 暂存及三色全刷，用户确认图案正确；truncated / html / oversize 已在 ESP8266 上实际拒绝。官网 1bpp BMP 也已下载并正确显示配对码。台架命令例：`f http://192.168.1.10:8080/api/render` 加回车；测试会暂停后台，用 `c` 恢复官网缓存，用 `d` 恢复后台。测试 URL 只在本轮命令中使用，服务器地址与 token 不会改为台架配置。

## 7. 重新编译

已固定 PlatformIO 平台版本 `espressif8266@4.2.1`，Arduino Core 3.1.2。ArduinoJson 6.21.5 已随源码放在 `firmware/lib/`，不必额外联网下载该库。

```powershell
pio run
pio run -t upload --upload-port COM5
pio device monitor --port COM5 --baud 115200
```

环境名：`epd_42_wft0cz15_bwr_esp8266_4mb`。新编译的镜像位于 `.pio/build/epd_42_wft0cz15_bwr_esp8266_4mb/firmware.bin`；`bin/` 中是本次交付时的快照，修改源码后应使用新构建文件。

桌面测试只需 Python 标准库与 C++11 编译器，实机串口脚本另外需要 `python -m pip install pyserial`：

```powershell
g++ -std=c++11 -Wall -Wextra -Werror -pedantic tests/image_codec_test.cpp -o tests/image_codec_test.exe
.\tests\image_codec_test.exe
python tests/test_mock_backend.py --decoder tests/image_codec_test.exe
python tools/verify_release.py
```

Linux/macOS 可将输出文件改为 `tests/image_codec_test` 并用 `./tests/image_codec_test` 执行。仓库的 ESP8266 CI 运行同一组桌面测试并编译此工程。

如果测试图 BUSY 超时，先确认屏幕型号和引脚。当前按 WFT 原驱动设置 **BUSY 低有效**，超时 120 秒后退出。若数据手册确认极性不同，可增加构建参数 `-D EPD_BUSY_ACTIVE_LOW=0`。本次实物已验证红色平面低有效，默认 `EPD_RED_ACTIVE_HIGH=0`；其他批次若确实整体反相，可设置 `-D EPD_RED_ACTIVE_HIGH=1`。没有 BUSY 刷新响应时会报告失败，不能只凭 SPI 发送结束认定刷新成功。

## 8. 来源与源码范围

上游：https://github.com/datascale-ai/inksight

基线提交：`ea73138e8f69b8632d39295afeab32c3560d92c4`，取得日期 2026-11-03。此包只包含可独立构建的 ESP8266 移植固件；后端和 WebApp 请使用上游项目。配网页面及部分接口沿用其 MIT 授权代码。根目录 `LICENSE` 保留上游授权，ArduinoJson 的 MIT 授权位于库内。

`src8266/` 为单独的平台实现，避免给原 ESP32 单文件状态机加入大量条件编译。若需合入上游，可保留原 `src/`，加入此 `src8266/` 和独立 PlatformIO 配置，再增加相应固件发布目标。

## 9. 0.1.1 实机修正

- 按实物修正红色平面极性；增加 BUSY 断言检测，避免未连接屏幕仍报告刷新成功。
- 将 HTTPS 嵌套路径上的静态 JSON 文档改为堆分配，减少 ESP8266 4KB continuation 栈压力；修正后成功完成证书验证和官网请求，未再复现原握手看门狗重启。
- 上电预留 5 秒串口诊断窗口；增加软件 SPI 和不改配置的图像 URL 台架测试。
- 用户已完成官网绑定并确认内容显示正常；仍未验证长期运行、断电中断写入、Wi-Fi 故障恢复及下一模式／远程刷新交互。

## 10. 0.1.2 固定满电显示

USB 供电板固定按满电显示：取图参数 `v=4.20`、心跳 `battery_voltage=4.20`，配网页显示 `100%`。默认值定义在 `src8266/config.h` 的 `FIXED_BATTERY_VOLTAGE`；不增加 ADC 或电池检测逻辑。


固定满电的验证补充：固件已经在取图参数和心跳中固定上报 4.20V（100%）。官网会缓存整张已渲染的图片，因此本次更新后用户仍看到旧电量；下次云端重新生成图片才会更新。用户表示无需设备端覆盖绘制，已移除该方案并将 COM5 恢复为 0.1.2。本版不修改缓存图像的像素。

## 0.1.4 活跃状态与 Wi-Fi 常驻

根因：0.1.2 遗漏 `/api/device/{mac}/runtime` 的 `mode=active` 上报，且每 30 秒查询状态；后端默认 runtime_mode=interval，并只在最近 8 秒内存在设备状态查询时认可 active。网页设置 always_active 不直接等于设备 runtime_mode。此显示不能证明 Wi-Fi 断开。

修正：联网就绪时上报 active，每次状态查询完成后等待 2 秒再次查询；设置 WIFI_NONE_SLEEP，禁用 Wi-Fi modem/light sleep。状态查询保持 HTTPS 连接复用，并缓存 TLS 会话；其他请求、取图、缓存显示、离线测试、暂停诊断和配网前释放状态连接，避免同时占用两份 TLS 内存。心跳仍每 10 分钟，不以心跳代替状态轮询。

屏幕全刷约 13 秒，取图或网络失败重连也会暂停状态查询；超过后台 8 秒窗口时网页仍可能短暂显示间歇。固件不因此进入睡眠或断开 Wi-Fi。要完全避免这类状态闪烁，需调整后端判定窗口或让刷新与状态查询并发，不属于本次修改。

## 0.1.5 断网与应用阻塞恢复

修正已配网设备在一次重连失败后永久停留在配网模式的问题。保存过 Wi-Fi 时，失败后每 30 秒重试；仅无保存网络或手动 `p` 命令进入配网。重新联网后重新上报活跃、发送心跳并立即取图，仍使用云端返回的刷新间隔。

状态查询的 HTTP 空闲超时缩短为 10 秒，图像下载仍为 60 秒。增加独立 SYS 定时器监控应用进度：一个操作连续 180 秒不返回就保存阶段到 RTC 并重启；下次启动打印 `[RECOVERY] Previous application stall`。普通 SDK 看门狗继续保留，不按设备运行时长定时重启。

`i` 增加运行时间、Wi-Fi 模式、配网/暂停/后台状态、重连次数和下次刷新倒计时。断线日志记录 SDK 原因码，不打印密码或 token。

实机故障测试命令（会暂时中断服务）：

- `z wifi-off` 加回车：关闭无线电至少 45 秒，在下一次 30 秒重试时恢复，验证失败后的重试和恢复，不修改保存的网络。
- `z stall` 加回车：制造持续 yield 的应用阻塞，验证约 3 分钟后自动重启和恢复取图。
- `python tools/recovery_bench.py wifi --port COM5 --seconds 130 --log wifi.log` 或 `stall --seconds 270` 可自动记录和检查上述测试，需要 pyserial。
- 常规运行时用 `python tools/recovery_bench.py scheduled --port COM5 --seconds 650 --log scheduled.log` 观察自然刷新；650 秒适用于当前 10 分钟间隔，其他配置需延长观察时间。

独立定时器依赖 SDK 仍能调度；完全阻塞 CPU 的故障仍由芯片原有看门狗处理。验证记录见 `hardware-test/recovery-015.md`，多日稳定性仍需继续观察。
