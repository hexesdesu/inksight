# 验证记录：0.1.5

## 2026-11-30 入库验证

工程迁入 `firmware/esp8266/` 后，PlatformIO release 构建通过且无警告；静态 RAM 和应用链接占用与历史 0.1.5 一致。重新构建的 BIN 与已实测归档 BIN 的 SHA-256 均为 `624def11275675f1f1a16678192036becde80d1bf8989828c0d6cce1ef4ef5f5`。

本机重新运行 C++ 解码器测试（含 2,000 个损坏头部样本）、5 组假后端协议测试，以及 `tools/verify_release.py`，全部通过。新增独立 GitHub Actions 工作流，运行桌面测试及 ESP8266 构建。此次没有进行新的串口连接、烧录或屏幕目视测试；下文硬件结论仍来自 2026-11-03～04。

最新构建日期：2026-11-04。ESP8266EX / CH340 COM5 / 26MHz 晶振 / 4MB Flash / 4.2 寸 UC BWR 400×300。历史测试日期见各小节。

完整屏幕与图像协议测试完成于 0.1.1；0.1.2 增加固定满电上报；0.1.4 修正活跃状态与连接复用；0.1.5 增加断网重试与应用阻塞恢复。各项证据分别保留，旧测试不等同于在最新版上全部重跑。

## 已完成的实机测试

| 项目 | 结果 |
|---|---|
| 写入 COM5、esptool 校验哈希 | PASS；仅写应用，未全片擦除；按用户要求不备份 Flash |
| LittleFS、原配网信息跨固件升级保留 | PASS |
| 软件 SPI / 2MHz HSPI 驱动 | PASS；调整排线方向后 BUSY 有响应 |
| 黑／白／红测试、左上白色标记 | PASS，用户确认 |
| BUSY / 红色平面极性 | BUSY 低有效；红色平面低有效；黑色平面低有效 |
| 全刷时长 | BUSY 实测约 13 秒，供电启动约 80ms |
| 配网页与 Wi-Fi 联网 | PASS；用户完成配网，设备取得局域网 IP |
| NTP、官网 HTTPS、设备 token/心跳请求 | PASS；保留证书链和主机名验证 |
| 官网图像 → LittleFS → 分行解码 → 全刷 | PASS：15,662 B BMP 配对提示；重启后 30,000 B 三色 raw；用户确认已绑定且内容显示正常 |
| 本地 raw 2bpp / HTTP chunked | PASS，各 30,000 B；经过实际下载、LittleFS 和屏幕；用户确认三色图 |
| 截断 / HTML / 400,001 B 超大响应 | PASS，正确拒绝，没有替换官网完整缓存 |
| 台架命令隔离配置 | PASS，测试后服务器仍为官网，官网缓存可恢复；台架不发送设备 token |

原握手阶段可重复发生 Soft WDT。将嵌套网络函数中的 JSON arena 从栈移到堆后，官网请求与完整下载成功，后续测试未再复现；没有禁用看门狗或关闭证书验证。仍观察到偶发 connection failed，后续重试成功。

内存快照：0.1.1 启动剩余堆约 44.5KB；本地下载和显示后约 43KB。官网 HTTPS 下载结束、TLS 尚未释放时约 12KB，释放后约 42KB。上述是日志采样值，不是握手期间绝对峰值测量。没有分配整帧 RAM 缓冲。

## 构建与桌面测试

| 项目 | 结果 |
|---|---|
| PlatformIO release | PASS，无警告；平台 4.2.1 / Arduino Core 3.1.2 / GCC 10.3.0 |
| 静态 RAM | 36,276 / 81,920 B（44.3%） |
| 应用链接占用 | 539,671 / 1,044,464 B（51.7%） |
| BIN 大小 | 543,824 B，含 eboot；烧录地址 0x0 |
| Arduino 镜像长度 / CRC | PASS：543,824 B / `0xeae2b16e` |
| 共享 C++ 解码器（首版已通过，0.1.1 未修改） | raw 黑0／白1／黄2／红3、BM 开头 raw、1/8/24 位 BMP、上下行方向、反向调色板、错误输入和 2,000 个损坏头部样本 |
| 假后端 5 组桌面测试（首版已通过） | token/配对、raw/BMP/chunked、截断、内容类型/长度和远程刷新；不替代实机测试 |

BIN SHA-256：`624def11275675f1f1a16678192036becde80d1bf8989828c0d6cce1ef4ef5f5`。

历史构建输出见 `hardware-test/build-0.1.5.txt`。仓库仅保存已验证的 0.1.5 BIN；调试 ELF 在本地构建后位于 `.pio/build/epd_42_wft0cz15_bwr_esp8266_4mb/firmware.elf`，必须与待分析固件的构建匹配。实机日志见 `hardware-test/`；入库时隐去了设备 MAC、局域网 IP 和配对码，串口名称统一为占位 COM5，未收录 Wi-Fi 密码或设备 token。历史测试结论与实测时序保留。

## 尚未验证

日志保留了 ROM 启动乱码；其中不可打印的串口控制字节已转为 `[0xNN]` 文本，便于在 GitHub 直接查看。该转换不影响后续固件状态行和实测数值。

下一模式、官网远程刷新、多日运行、真实路由器掉线的原因与边界、断电中断写入、电源与温度边界。0.1.5 的受控故障恢复测试另列于 `hardware-test/recovery-015.md`。用户已完成网页绑定并确认官网内容显示正常。

## 复现

```powershell
pio run
.\tools\flash.ps1 -Port COM5 -Baud 460800
g++ -std=c++11 -Wall -Wextra -Werror -pedantic tests/image_codec_test.cpp -o tests/image_codec_test.exe
.\tests\image_codec_test.exe
python tests/test_mock_backend.py --decoder tests/image_codec_test.exe
```

## 0.1.2 固定满电

上游 `calc_battery_pct` 将 4.20V 映射为 100%。本版在渲染请求与心跳中使用同一固定值，配网页也显示 100%，不读取 ADC。已通过 release 编译、镜像长度/CRC 校验、COM5 烧录哈希验证以及官网 HTTPS 取图和全刷。日志见 `hardware-test/fixed-full-battery.log`。


固定满电的验证补充：固件已经在取图参数和心跳中固定上报 4.20V（100%）。官网会缓存整张已渲染的图片，因此本次更新后用户仍看到旧电量；下次云端重新生成图片才会更新。用户表示无需设备端覆盖绘制，已移除该方案并将 COM5 恢复为 0.1.2。本版不修改缓存图像的像素。

## 0.1.4 活跃状态与 Wi-Fi 常驻

根因：0.1.2 遗漏 `/api/device/{mac}/runtime` 的 `mode=active` 上报，且每 30 秒查询状态；后端默认 runtime_mode=interval，并只在最近 8 秒内存在设备状态查询时认可 active。网页设置 always_active 不直接等于设备 runtime_mode。此显示不能证明 Wi-Fi 断开。

修正：联网就绪时上报 active，每次状态查询完成后等待 2 秒再次查询；设置 WIFI_NONE_SLEEP，禁用 Wi-Fi modem/light sleep。状态查询保持 HTTPS 连接复用，并缓存 TLS 会话；其他请求、取图、缓存显示、离线测试、暂停诊断和配网前释放状态连接，避免同时占用两份 TLS 内存。心跳仍每 10 分钟，不以心跳代替状态轮询。

屏幕全刷约 13 秒，取图或网络失败重连也会暂停状态查询；超过后台 8 秒窗口时网页仍可能短暂显示间歇。固件不因此进入睡眠或断开 Wi-Fi。要完全避免这类状态闪烁，需调整后端判定窗口或让刷新与状态查询并发，不属于本次修改。

实机依据见 `hardware-test/active-keepalive-start.log`、`active-keepalive-steady.log` 和 `active-keepalive-running.log`。最终连续 19 次查询均为 runtime=active / online=1 / WiFi=3 / sleep=0；复用后请求实测 70～1414ms，多数在 70～650ms；结合 2 秒间隔，均小于后端 8 秒窗口。持有轮询 TLS 连接时堆约 11KB，取图前会释放该连接。启动时仍遇到过慢连接或失败重试，此结论限于正常轮询阶段。台架后端同步支持 runtime 上报与校验，5 组桌面测试通过。

## 0.1.5 断网与阻塞恢复实测

2026-11-04 在 COM5 编译、烧录和校验通过。修复已配网设备重连失败后永久停留在配网模式的代码路径，改为每 30 秒重试。补充断线原因与应用状态日志；状态查询空闲超时为 10 秒，新增 180 秒应用进度保护。

受控关闭无线电至少 45 秒后，设备经历两轮失败重试，随后自动恢复原网络、活跃上报、官网取图及全刷，全程未进入配网模式。制造持续 yield 的应用阻塞后，独立 SYS 定时器在 180,538ms 触发重启，RTC 保留阶段，随后自动联网取图、全刷成功。原 SDK 看门狗仍保留。

随后只读取日志，等待一个完整 10 分钟自动刷新周期：心跳返回 200，定时取图下载新的 30,000 B 三色数据，全刷 BUSY 为 12,980ms，刷新成功；没有发送手动刷新命令。配网与绑定保留，固件没有恢复睡眠功能。

详细观察边界、相对时间和复现命令见 `hardware-test/recovery-015.md`，日志为 `recovery-015-start.log`、`recovery-015-wifi.log`、`recovery-015-stall.log`、`recovery-015-scheduled.log`。多日稳定性、真实路由器故障边界及上午第一次阻塞的具体原因仍未确定。
