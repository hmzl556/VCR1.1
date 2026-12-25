# 仓库规则（给 AI 助手，也给人）

本工程是 BARROT BR1601 的 4G 蓝牙语音遥控器固件（GY/T 407-2024 合规）。

## 一、注释与文档必须与代码同轮同步

**这是硬性要求。历史上反复出现的返工都源于此。**

改代码的同一个响应里，必须一并改掉所有因此失效的内容：

| 改动 | 必须同步 |
|---|---|
| 改灯色 / 灯效 | 该函数的注释、模块头注释、`docs/` 对应章节、README 对应章节 |
| 改键号 / 键位语义 | 注释里的键号、`README.md` 键号口径表、`docs/` 表格 |
| 改宏/函数/变量名 | 引用它们的注释、`docs/` 里的伪代码与代码块 |
| 改阈值 / 失败码 / 时序 | 注释里的数值、文档表格、测试断言里的期望值 |
| 改对外可见的日志文本 | 注释与文档里引用的日志样例 |
| 改 Flash/RAM 布局 | `docs/` 里的预算表、`ble.bin.sha256` |

交活前自检三问：

1. 我改的每一条注释，描述的行为还是真的吗？
2. 我引用的每个键号 / 宏 / 日志字符串，grep 一遍确认拼写与取值一致吗？
3. 我改的行为，`docs/` 和 `README.md` 里有没有一处还在说旧话？

只改注释的提交是允许且鼓励的——发现不同步就顺手修，别留着。

## 二、键号口径

- 唯一权威定义：`bleuart/inc/key_ids.h` 的 `TASK_KEYSCAN_*`。**代码里禁止写裸数字键号。**
- 键号 == 原理图丝印号 == 逻辑键号（K1~K29），三者恒等。「序号」是另一回事（上键是 K5、序号 8）。
- 旧文档里的 `KEY1..KEY18` / `KEYSCAN_KEY1..29` 已于 2026-12-03 作废，对照表在 `README.md` 的「键号口径」。
- 组合键伙伴键是 **K23 机顶盒业务**，不要写成「电视机业务 K23」（K12 才是电视机业务）。

## 三、提交纪律

- **不擅自 `git commit` / `git push`**，等用户明确说「提交」。
- 不 `--amend` 已有提交，不 `--force-push`，不 `--no-verify`。
- 上板验证通过后再提交。

## 四、构建与验证

```
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\build.ps1"
```

测试（全部 Python，逐条跑）：

```
python tools\test_ir.py            # 红外/按键/学习/组合键/发送路由
python tools\test_upg_flow.py      # 键值下载协议
python tools\test_base_merge.py    # OTA/AES/UPG 原语/会话
python tools\test_battery.py       # 电量
python tools\test_baud_driver.py   # 波特率
python tools\test_cat1_pins.py     # CAT1 引脚
python tools\test_manual_upgrade_check.py
python tools\test_rc_hs.py         # RC-HS1 握手
python tools\test_voice_transport.py
python tools\test_audio_dc.py      # 语音起音直流去除（PcmRemoveDc）
python tools\test_timebase.py      # app_now_ms 32 位扩展时基（28 位 23.3h 回绕累加）
python tools\test_time_sync.py     # 时间锚点/上报时间，32 位毫秒回绕
python tools\check_static.py       # 静态分析，12 条诊断是基线，不许变多
```

`tools\test_rc_session.py` 在 64 位 gcc 上因 `pointer-to-int-cast` + `-Werror` 天然失败，是测试脚手架老问题，与改动无关。

**验证「纯注释改动」的方法**：改完重新构建，`ble.bin` 的 SHA256 必须与改前完全一致。注意两个例外会让 SHA 变化但代码没变——① 改动了日志字符串长度（ARMCC 把字面量算进 Code）；② 重命名了静态符号（链接器按名字排序放置）。这两种情况要说明清楚，别假装是零改动。

## 五、不许动的东西

- `startup_br1601x.s` 的 `Heap_Size`（8192）——用户实测改小必出问题。
- `ble_dtss.sct` 里 `MCU_STACK` 的 `UNINIT`——去掉会让 0xA5 栈填充被 `__scatterload_zeroinit` 抹掉，栈水位恒 0。
- `RW_IRAM1` 余量为 0，加任何静态变量都会 `L6220E`；新变量用 `__attribute__((zero_init))` 踢进 ZI。

## 六、文件编码

所有源文件是 **UTF-8**（`gmem.h`、部分 `docs/` 带 BOM，其余不带）。

- 改含中文的文件用 `edit` 工具或 Python 按字节写。
- **禁止**用 PowerShell `Set-Content` / `Out-File` 覆盖源码——曾把 `gmem.h` 写成 ANSI，35 个中文字符变 `?`。
- **禁止**用 PowerShell here-string 管道喂给 `python -` 来写中文，控制台编码会把中文变成 `?`。需要插入中文就分开：ASCII 部分用脚本，中文部分用 `edit`。
- 每次改完中文文件，用 Python 复核：能 `decode('utf-8')` 且 `count('\ufffd') == 0`。
