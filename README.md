# DTS6005 HIST RAM 工具

一个基于 Qt Widgets 和 Qt SerialPort 的轻量级串口工具。支持：

- 单地址读取 HIST RAM 的 4 字节值；
- 单地址写入并立即回读校验；
- 指定起止偏移、步长的连续读取；
- 对指定范围写入相同的值，并逐项回读校验；
- 一键读取全部 RAM，或将全部 RAM 写为同一个值并逐项校验；RAM 大小默认 2 KiB，可在界面调整；
- 结果导出为本地 TXT；
- 完整的 TX/RX 十六进制帧、超时与错误日志。

## 协议实现

帧格式：`A5 09 20 CMD 00 LEN_H LEN_L DATA CRC_H CRC_L`。

- 读命令 `CMD=04`：DATA 为 `addr_H addr_L 04`；
- 写命令 `CMD=03`：DATA 为 `addr_H addr_L 04 value_3 value_2 value_1 value_0`；
- CRC 是 CRC-16/Modbus，初值 `FFFF`、多项式 `A001`，覆盖 `HEAD` 到 DATA 末尾，发送顺序为高字节、低字节；
- 读响应预期 DATA 为 `addr_H addr_L 04 value_3 value_2 value_1 value_0`，界面按左高右低显示 `0x12345678`；
- HIST 地址使用字节偏移，限制为 `0x0000` 到 `0x07FF`（2 KiB）。

若实际固件的写入值采用小端，请仅调整 `mainwindow.cpp` 中 `sendNext()` 写命令追加 value 的四个字节顺序，以及读响应拼接 value 的顺序。

## 构建

要求 Qt 5 或 Qt 6，且安装 Widgets 和 SerialPort 模块。可直接用 Qt Creator 打开 `HistRamTool.pro`，或使用 CMake：

```bash
cmake -S . -B build
cmake --build build
```

运行生成的 `HistRamTool`。默认串口参数是 `921600 / 8N1 / 无流控`。

## Windows 便携包

Windows 下执行 `scripts/package-windows.ps1`，会生成 `dist/HistRamTool-windows-x64.zip`。解压后直接运行 `HistRamTool.exe` 即可，目录内已包含 Qt DLL、Windows 平台插件和 MSVC 运行库，无需在目标机器安装 Qt。

项目同时提供 `.github/workflows/windows-portable.yml`：推送 `v*` 标签或在 GitHub Actions 手动触发后，可下载同名 Windows 便携包构件。
