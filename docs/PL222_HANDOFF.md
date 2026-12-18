# TB710FU PL222 与 PL223 交接指南

## PL223 实机更新

平板本地编译的内核提交为 `ca4e61292dcfa7de216da47ea1be78b2e0921414`，
启动后 UUID 为 `687DD3C9-952F-3A7B-8C42-9E792B6EA11F`。登录前硬解
已自动注册。刷写前按授权将 B 槽重试标志从 0x17 恢复为 0x27，
A 槽保持 0x73，主备 GPT 和两个 B 槽镜像写入范围均已回读。
本地记录在 `out/pl223/hardware-result.json`，签名包和备份分别在
`out/pl223/signed/` 与 `out/pl223/edl/`。

Safari 使用本地网页内嵌视频。1080p AVC、HEVC 和 4K Main10 的画布
采样均验证了画面变化。以下计时测试关闭了像素读回。

| 4K Main10 边播边滚动 | 呈现帧数 | 滚动间隔 p95 | 最长间隔 |
| --- | ---: | ---: | ---: |
| 8 秒第一轮 | 239/240 | 10 ms | 41 ms |
| 8 秒第二轮 | 240/240 | 9 ms | 44 ms |
| 8 秒第三轮 | 240/240 | 9 ms | 35 ms |
| 16 秒 | 480/480 | 9 ms | 43 ms |

七轮视频测试均播放到结尾，输入、Iris 输出、AVD 交付相等，关闭计数
匹配，无新增驱动错误。脚本统计的是网页动画回调间隔，仍有偶发长间隔。

下方两张系统 HEIC 的 RGBA 哈希与 PL222 一致，均通过硬解测试。
另用 [透明度样本](APPLE_AVD.md#pl223-sequence-negotiation) 复现了
Profile 4 创建失败。图像 RGBA 哈希相同，但硬解测试仍失败。返回值由
PL222 的参数错误变为不支持（0xe00002c7），未出现二次清理错误。
登录阶段另有三次不支持的创建请求，最后一次记录为 Profile 4。
不能仅凭该值确定三次请求都来自透明图片。请保留软件回退，并分别检查
`unsupported`、`invalid`、`rejected_profile` 和媒体错误计数。

## PL222 版本记录

PL222 已在平板本地编译、签名并通过 EDL 刷入。内核源码提交为
`5e09ff7194bb792e0c9410b5ceca97e15808c85b`，运行时内核 UUID 为
`A30546C7-BBC7-30D4-AC94-809574DC1156`。macOS 版本为 27.3
（26C5035r）。登录前已确认 Iris AppleAVD 服务自动注册。

下列记录对应 PL222。后续版本请先核对 `sysctl kern.uuid`、当前提交和
对应签名回执。另见 [AppleAVD 技术记录](APPLE_AVD.md)。

## 日常使用

正常开机后直接打开 Safari。检查注册状态

```sh
sysctl kern.tb710fu_iris33_avd
sysctl -n hw.tb710fu_iris33_status
```

注册状态为 1 表示已启用。0 表示未注册，2 表示注册中，负值表示
初始化失败。需要排查时同时检查 `vtpv`、`avd` 和 `video` 计数。
需要启动时关闭自动注册，可设置启动参数 `tb710fu-iris33-avd=0`。
保留标准 PV 传输时，登录后可用 `sudo sysctl kern.tb710fu_iris33_avd=1`
手动请求注册。此操作须在 Safari 关闭时执行。

## 实测与限制

- 4K HEVC Main10 8 秒边播边滚动三轮，Safari 分别报告呈现 239、240、
  239 帧。滚动间隔 p95 为 10、9、10 毫秒，最大间隔为 34、34、30 毫秒。
- 16 秒 480 帧测试报告呈现 478 帧，滚动 p95 为 9 毫秒，最大为 47 毫秒。
  每轮硬件交付与输入匹配，包含第二会话的额外一帧，无新增媒体错误。
- 512×512 HEIC 和 36 块组成的 6016×6016 HEIC 分别交付 2 和 72 张
  解码图像，RGBX SHA-256 与刷入前一致。每张图只增加一个会话，
  每块被提交两次，具体原因未确认。
- 仍有偶发滚动长间隔，呈现指标来自 Safari 回调。上述测试关闭 Canvas
  读回以减少测试开销。登录初期累计三次创建失败，日志确认其中一次为
  512×512 分块会话。PL222 未复现此前的额外清理错误。
- 目前支持范围以未加密的逐行扫描 AVC、HEVC 和符合 Main 兼容条件的
  HEVC Still Picture 为主。10 位非零画布偏移、保护内容和长期稳定性
  尚未验证。死机根因本轮未继续调查。

## 复测

关闭其他播放，保持 Safari 测试页在前台。使用已知帧数的本地样片

```sh
python3.13 scripts/tests/tb710fu_safari_inline.py /path/to/4k.mp4 240 --scroll --timing-only
clang -fobjc-arc -O2 scripts/tests/tb710fu_heic_tiles.m -o /tmp/tb710fu-tiles \
  -framework Foundation -framework ImageIO -framework CoreGraphics
/tmp/tb710fu-tiles "/Library/User Pictures/Flowers/Whiterose.heic" 2
/tmp/tb710fu-tiles "/System/Library/Desktop Pictures/iMac Blue.heic" 72
```

Safari 测试去掉 `--timing-only` 可检查画面采样。检查报告中的
`n`、`scroll`、`delta`，并核对 HEIC 的 RGBX 哈希。计数器为系统全局
累计值，后台解码会干扰结果。两种测试均应检查新错误和会话关闭情况。
HEIC 的第二个参数是该测试路径下预期的硬件交付数，需按文件和调用方式核定。

## 构建与刷入记录

遵循 [构建与刷入技能](skills/tb710fu-build-flash/SKILL.md) 和其引用的
build、flash 指南。PL222 通过本地编译、预链接、DarwinBoot 解析、GPU
检查、FAT 回读和 AVB 签名验证。此次仅写入 LUN4 的
`vendor_boot_b` 和 `vbmeta_b` 首扇区，均回读一致。主备 GPT 显示
A=0x73、B=0x1F，未调整 GPT。

本地证据保存在 `out/pl222/`，其中 `signed/` 为签名包，
`edl/before/` 与 `edl/flash/` 为备份及回读，`boot.log` 为启动输出。
签名回执 SHA-256 为
`4BCAB02EC2DE3C95A13E1D9249A78D9D58777CD791D06359A09AF6C007843C0E`。
备份和签名镜像包含设备数据，禁止提交到公开仓库。

## 后续维护

重点查看 `AvdSequence.h` 的 SPS 校验、`AvdQueue.inc` 的画布边界和
缓存同步，以及 `VtParavirt.cpp` 的开机注册。对残余创建错误先采集
对应进程的 AppleVideoDecoder 日志及输入参数，再扩展支持范围。
刷机前核对当前 B 槽基线、重试标志和签名，使用技能中的备份与回读流程。
此前未授权的 GPT 修改应停止并单独处理。
