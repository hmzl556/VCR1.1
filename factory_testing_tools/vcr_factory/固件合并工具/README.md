# VCR固件合并工具

将 Bootloader HEX 与用户程序 APP1 HEX 合并为一个 Intel HEX，并同时输出连续的合并 BIN，供工厂新板**一次全擦烧录**。

窗口标题带构建时间版本，例如 `VCR固件合并工具(202612251645)`，格式与厂测工具 `VCR_TestTool_V0.4(yyyyMMddHHmm)` 一致。

## 目录内容

| 文件 | 说明 |
|------|------|
| `VCR固件合并工具.exe` | 工厂直接使用的图形界面程序 |
| `src\` | C# WinForms 源码 |
| `assets\make_icon.ps1` | 图标生成脚本，风格与厂测工具一致 |
| `assets\VCRHexMerge.ico` / `.png` | 程序图标与预览图 |
| `build.ps1` | 重新编译并运行自检 |
| `make_factory_hex.py` | 原有命令行合并脚本，可作自动化/回归用途 |

## 图形界面使用

1. 双击 `VCR固件合并工具.exe`。
2. 程序会自动查找并填入默认文件：
   - Bootloader：`引导程序-bootloader-新\prj\Objects\boot.hex`
   - 用户程序 APP1：`bleuart\prj\Objects\ble.hex`
   - 合并后的 HEX：`artifacts\factory\VCR1_factory_220K.hex`
   - 合并后的 BIN：`artifacts\factory\VCR1_factory_220K.bin`（默认与 HEX 同目录同名，扩展名为 `.bin`）
3. 也可以点对应行的「浏览…」，或把 HEX 文件直接拖到输入框。
4. 选择后程序立即校验并显示地址范围、数据大小（B / kB）；导入 APP1 时还会自动识别并显示固件版本号。
5. 点击「合并并生成 HEX + BIN」，一次写出并回读校验两个输出文件。
6. 合并成功后，界面显示两个分区的地址表、数据字节数、地址段数及 HEX SHA256；「运行日志」还显示 BIN 文件路径、范围、大小和独立 SHA256，以及回读校验结果。
7. 修改「合并后的 HEX」路径时，「合并后的 BIN」默认自动跟随为同名 `.bin`；也可在 BIN 行单独点「另存为…」指定其他位置。
8. 合并成功后点 HEX 行的「另存为…」会把已生成的 HEX 与对应 BIN 一起另存到新 HEX 所在目录；点 BIN 行「另存为…」只另存 BIN。若尚未合并，「另存为…」只修改输出路径，仍需点击合并按钮才会写出文件。

工厂烧录时在烧录工具中选择生成的合并 HEX，执行一次：

```
全片擦除 + 编程 + 校验
```

认证密钥（`0x0107D000`）等设备数据必须在本次烧录**之后**由产测写入，否则会被全擦清掉。

## 地址与校验规则

| 区域 | 允许地址范围 | 规则 |
|------|--------------|------|
| Bootloader | `0x01000000 ~ 0x01003FFF` | 起始地址必须为 `0x01000000`，最大 16KB |
| APP1 | `0x01004000 ~ 0x0103AFFF` | 起始地址必须为 `0x01004000`，最大 220KB |

程序同时校验：

- Intel HEX 格式、记录长度、校验和、EOF；
- 同一文件内重复地址；
- Bootloader / APP1 地址范围和起点；
- 两个镜像地址不重叠；
- 输出 HEX、BIN 不能覆盖输入文件，二者路径也不能相同；
- 写出后分别回读 HEX、BIN 并比对完整内容；
- HEX 合并结果保留原始地址段，不写入 APP2 及后续数据分区；
- BIN 从 `0x01000000` 连续排到合并镜像最后一个有效字节（结束地址 `0x0103xxxx`），地址空洞按 Flash 擦除值 `0xFF` 填充，不额外补齐到分区末尾；因此 BIN 数值偏移 0 对应烧录地址 `0x01000000`。

## 命令行用法

```powershell
# 合并指定文件；默认同时输出同目录同名的 out.bin
VCR固件合并工具.exe --merge boot.hex ble.hex out.hex --log merge.log

# 单独指定 BIN 输出路径
VCR固件合并工具.exe --merge boot.hex ble.hex out.hex --bin custom.bin --log merge.log

# Python 命令行脚本同样同时生成 BIN，默认路径为 --out 对应的 .bin
python make_factory_hex.py --out artifacts\factory\VCR1_factory_220K.hex

# 运行内置自检（返回码 0 为通过）
VCR固件合并工具.exe --self-test selftest.txt
```

## 重新编译

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "factory_testing_tools\vcr_factory\固件合并工具\build.ps1"
```

编译使用系统自带的 .NET Framework 4.x `csc.exe`，无需安装 .NET SDK。构建脚本把当前本地时间 `yyyyMMddHHmm` 写入临时 `BuildInfo` 参与编译并显示在窗口标题；先运行 11 项合并/校验/配对 BIN 自检，通过后生成带图标的 exe。
