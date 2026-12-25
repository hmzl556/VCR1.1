# VCR固件合并工具

将 Bootloader HEX 与用户程序 APP1 HEX 合并为一个 Intel HEX，供工厂新板**一次全擦烧录**。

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
   - 输出文件：`artifacts\factory\VCR1_factory_220K.hex`
3. 也可以点对应行的「浏览…」，或把 HEX 文件直接拖到输入框。
4. 选择后程序立即校验并显示地址范围、数据大小（B / kB）；导入 APP1 时还会自动识别并显示固件版本号。
5. 点击「合并并生成 HEX」。
6. 合并成功后，界面显示两个分区的地址表、数据字节数、地址段数和输出文件 SHA256。
7. 如需保存到其他文件夹，合并成功后点击「另存为…」选择新位置，程序会立即把已生成的合并 HEX 另存过去；若尚未合并，「另存为…」只修改输出路径，仍需再点「合并并生成 HEX」才会写出文件。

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
- 输出文件不会覆盖输入文件；
- 写出后回读比对完整内容；
- 合并结果保留原始地址段，不写入 APP2 及后续数据分区。

## 命令行用法

```powershell
# 合并指定文件
VCR固件合并工具.exe --merge boot.hex ble.hex out.hex --log merge.log

# 运行内置自检（返回码 0 为通过）
VCR固件合并工具.exe --self-test selftest.txt
```

## 重新编译

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "factory_testing_tools\vcr_factory\烧录组合工具\build.ps1"
```

编译使用系统自带的 .NET Framework 4.x `csc.exe`，无需安装 .NET SDK。构建脚本会先运行 9 项合并/校验自检，通过后生成带图标的 exe。
