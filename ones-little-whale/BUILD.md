# 编译、测试与刷写

## 环境

- AlphaPi One S，ESP32-S2，8 MB Flash，2 MB PSRAM。请先核实板型、屏幕和引脚，板型相近不代表兼容。
- Python 3.10 或更高版本，ESP-IDF 6.0.1。请使用已激活的 ESP-IDF 终端。Windows 建议解压到较短、无空格的英文路径，例如 `C:\ones`。
- 首次编译会使用组件管理器下载依赖。准备脚本只需要 Python 标准库，不会自动刷写。

## 组装项目

在含有 `prepare.py` 的目录运行以下命令。

```sh
python prepare.py
cd work
idf.py -D IDF_TARGET=esp32s2 build
```

若无法直接访问 raw.githubusercontent.com，可手动从[固定版本仓库](https://github.com/zhaohui384/AlphaPi-OneS-Desktop/tree/03153dde21ccc87602ee42fa4e9982d3a5a3323e)下载其中的 `AlphaPi-OneS-source.zip` 文件。请保留原 ZIP，仓库的「Download ZIP」是另一份文件。回到分享包根目录运行以下命令。

```sh
python prepare.py --base AlphaPi-OneS-source.zip --output work-local
cd work-local
idf.py -D IDF_TARGET=esp32s2 build
```

脚本校验原包 SHA-256 为 `b860ab3b264264fe3b60da95e56391efa072329ec1004c87427248cfee9d391b`。校验错误时请换回上面的原包。输出目录必须是新路径，避免覆盖你已经改过的代码。

`src/` 存放新增的板级源码。`changes.json` 保存已有文件的逐行修改。数组 `[a,b]` 表示从原文件保留行号 a 至 b-1 的内容，行号从零开始，字符串为新增文本。`ones.config` 是用于本项目的完整 ESP-IDF 编译配置。生成的板目录位于 `work/main/boards/alphapi-one-s-desktop/`。如需改代码，可以直接在生成的工程里修改，再执行 build。修改生成目录之后请自行保存变更。

## 可选的电脑自测

完成编译后，回到有 `prepare.py` 的目录。需要电脑本机的 C、C++17 编译器，不能用 ESP32 的交叉编译器。测试会自行编译工程依赖里的 cJSON，使用临时模拟存档，不访问 One S 或网络。

```sh
python tests/run.py
```

也可指定本机 Zig 0.14.1 路径和实际工程目录，例如 `python tests/run.py --zig C:/tools/zig/zig.exe --project work`。测试覆盖托管接回、延迟校时、保存重载、原词库迁移、分组、导入导出、2,300 词四轮复习、勋章重复领取与容量边界。

## 上机前先备份

生成项目的分区表在 `partitions/desktop.csv`。应用位于 `0x20000`，上限 `0x4e0000` 字节。资源位于 `0x500000`，存档位于 `0x700000`。以上均为本项目布局，其他固件的地址可能不同。

先确认 USB 数据线、串口和设备下载模式。某些 One S 只有 A/B/C/D 四键，没有独立的 BOOT 键，进入方式请以对应批次说明为准。以下命令在生成的工程目录执行，采用 ESP-IDF 6.0.1 随附的 esptool 语法。把示例中的 `COM7` 改为实际端口，备份文件请用未使用过的文件名。

```sh
python -m esptool --chip esp32s2 --port COM7 --baud 115200 --no-stub --after no-reset read-flash 0 0x800000 ones-backup.bin
python -m esptool --chip esp32s2 --port COM7 --baud 115200 --no-stub --before no-reset --after no-reset verify-flash 0 ones-backup.bin
```

确认备份为 8,388,608 字节并校验通过，单独保存在非公开目录。备份可能含网络密码、设备身份和学习记录。读取中断、型号不符或分区布局不明时，请先停止刷写。

### 已使用相同引导和分区的旧版小鲸

在确认分区匹配后，可仅更新应用，以保留原有配置和存档。设备仍在下载模式时运行以下命令。

```sh
python -m esptool --chip esp32s2 --port COM7 --baud 115200 --no-stub --before no-reset --after no-reset write-flash 0x20000 build/xiaozhi.bin
```

### 从其他系统首次安装

切换分区布局可能导致原来的配置和存档无法继续使用。完整备份后，核对 `build/flash_args`、设备容量和分区，以本次生成的工程为准。在确认要替换原系统后，从正常连接状态运行 `idf.py -p COM7 flash`。不要向型号不同的设备写入，不要把其他人的整机备份写到本机。

刷写并校验完成后，如仍在下载模式，用电源开关关机约 5 秒再开机。看到小鲸房间后先试 A 互动、B 返回。选择成长 → 安心托管 → A 确认，回到房间应显示「按 A 接我回家」。按一次 A 接回，等待保存完成，再关机重启验证。

## 已知限制

- v5.4 的学习与联网功能在 One S 测过。v5.4.1 的快捷接回、延迟校时和存档恢复在电脑上使用固件代码测试，仍待实机验证。
- 最多容纳 3,000 条不同的学习记录，旧词也会占位置。词包标识与英文和释义有关，改动释义可能被当成新词。
- 热点和局域网管理接口仅适合受信环境。仅在需要配网时打开热点。
- 此仓库未提供固件二进制、个人配网资料、消息桥接服务或固件自动更新。
