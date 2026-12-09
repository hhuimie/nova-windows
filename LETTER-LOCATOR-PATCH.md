# 官方主线 + 独立字母定位补丁

> **2026-12-09 下午新结论（先读）：① 本机定位修饰键实测是 Ctrl(4) 而不是 Alt(8)**（注册表 HKCU\Software\Nova 两视图一致 + 设置界面显示「Ctrl（默认）」），因此 Alt+字母从来不是定位组合，记事本弹菜单是**配置导致的必然结果**；安装器/界面不存在把 Alt 写成 Ctrl 的缺陷。② 真实宿主**没有定位专用日志**（LogLevel 未开、nova_ui.log 按设计不含定位信息、glog 只记属性名），取证缺口已确认。③ 顺带查出**宿主被 Nova 打死**的真实故障：WeaselUI/d2d.cpp 的 D2D1_DEBUG_LEVEL_INFORMATION 把 D2D 调试层拉进宿主，候选窗体绘制时 DebugBreak 直接终止宿主进程（Notepad2 在候选窗体弹出后 3.6 秒被杀），已用最小探针复现同一异常码。④ 用户新规格：**有候选框时定位快捷键完全归输入法**（修饰键边沿与字母都不下发应用），已实现并双架构回归通过。⑤ 本机设置已改为 修饰键=Alt(8)、接管范围=全部 A-Z(1)。新包 **1.0.5.11-locator** 待 CI 出包后交付。
> **最新实测反馈（2026-12-09）：用户测试 1.0.5.10 后，记事本 Alt 仍有问题，Ctrl+Z 在部分应用仍有问题。真实宿主未通过；CI 成功不代表故障已修复。未新增 TSF 定位专用日志。新会话请优先读[真实宿主失败交接](<HANDOFF-LOCATOR-HOST-FAILURE.md>)。**

> **当前阶段：**动态候选集合、Alt-only 与快捷键泄漏修复已完成本地及 CI 验收。源码 HEAD 为 `2fb519472f9481600659aa7ad70668fa2413adeb`；run 48233932238 全部 success，含 x64/Win32 构建、构建出的 Rime 验证、installer/settings smoke 与产物上传。`1.0.5.10-locator` / PE `1.0.5.10` 已下载并核验来源与哈希；x64 隔离真实 Rime 的本地结果仍为 37,173 checks、0 failures。Chrome/记事本物理键盘与 Alt 系统边沿菜单仍待用户复测，自动回调模型不能保证每个宿主。旧 `1.0.5.9-locator` 含快捷键泄漏 bug，不代表修复结果。详细要求见[接管交接](<F:/DSH/WorkSpace/nova-upstream-locator/HANDOFF-LOCATOR-TAKEOVER.md>)。

## 基线与范围

- 用户所说的 main 对应此仓库的官方默认分支 **nova**。
- 起点为官方提交 [37e3628a46896d6776471246630daf16d79a55ed](https://github.com/nova-ime/nova-windows/commit/37e3628a46896d6776471246630daf16d79a55ed)。
- 独立工作区：F:/DSH/WorkSpace/nova-upstream-locator；分支 feat/letter-jump-upstream。
- 旧 fork 分支及未提交现场原样保留；不依赖、等待或下载旧 CI 产物，不把旧安装包当作本分支产物。
- 起始 e92adff 时整个 WeaselTSF 目录与官方基线一致；当前仅为定位Preserved注册、授权及单一派发改动必要的TSF文件，未移入旧 fork 的时间戳配对结构或原生定向诊断。
- 不带候选范围过滤、候选排序、模型/词库更换、AUX 导入器修复、旧 Space 实验或插件框架改造。

## 功能

- 未上屏组词期间，默认 Ctrl + A–Z 定位输入串内部；也可选 Alt、Ctrl+Alt 或关闭。
- 任意字母模式：停在匹配字母**后**；另有音节首字母前、整个音节后两种模式，默认音节前。
- 首次从最左匹配开始，重复按同字母向右循环；使用当前全拼/双拼原码及其内部坐标映射。
- 关闭、英文、无组合等状态不触发；匹配组合中无对应字母时保持原位置。定位不上屏，Space 仍走现有整句提交。
- 设置入口为“设置 → 选项 → 字母定位”，包含修饰键、定位方式和接管范围；默认 scope=0 的“当前候选可定位字母”随定位方式变化：mode0 识别候选原码中全部字母，mode1/2 仅识别音节原码首字母。集合外放行；scope=1 全 A–Z 下无匹配也吃键但不定位，不触发应用快捷键。

**宿主边界：**最终 Alt 策略是 Alt 本身 down/up 均返回 FALSE、旁路普通 Rime，只有命中字母按定位归属返回 TRUE；已接管字母保留阶段/释放消费债务。不能由“命中字母已吃键”外推完整 Alt 系统边沿对应用不可见，也不能声称菜单已经解决。默认 scope=0 按当前定位方式选择候选可定位字母（mode0 全部原码字母，mode1/2 音节原码首字母），集合外正常放行；scope=1字母miss仍吃键且不触发undo。AltGr、Shift、Win不得误拦。Chrome/记事本小写Alt+W、菜单、左右键和Alt提前释放仍待重启新进程后的真实键盘验收；TSF不是全局抢键保证。

## 模式与接管范围矩阵

动态集合限于当前候选半开范围 `[start,end)` 内的小写原码字母，不折叠大写，不纳入范围外尾码。mode1/2 仅取完整音节的首原码字母，不包含 `wwufme` 的 `f/e`。以小鹤原码 `wwufme` 的候选原码块 `ww / uf / me` 为例：

| 定位方式（NovaLetterJumpMode） | scope=0 动态集合（默认） | scope=1 全 26 字母 |
|---|---|---|
| 0 任意字母 | 原码全部字母：`w/u/f/m/e`；匹配字母后定位，w 连按在 1/2 循环 | 全 A–Z；无匹配也吞键且不移动 |
| 1 音节前（默认） | 仅音节原码首字母：`w/u/m`；w 定位到 0 | 全 A–Z；无首字母匹配也吞键且不移动 |
| 2 整个音节后 | 仅音节原码首字母：`w/u/m`；w 定位到 2 | 全 A–Z；无首字母匹配也吞键且不移动 |

`wwufmeb` 的尾 `b` 未被候选树覆盖，属于 pending，不能当成候选，三种 mode 均不把它加入 scope=0；scope=1 接管 b，未命中时吞键且不改文本/光标。

模式切换须对当前组词即时生效：在候选数据未刷新的情况下，0→1/2 后下一定位键即放行 `f/e`，1/2→0 后即接管 `f/e`；注册、Test/Real、Preserved 与派发必须选同一当前集合，无需再输入或重启。已接管按键的消费债务沿用既有规则。

设置存储不迁移：`NovaLetterJumpMode=0/1/2`（默认 1）、`NovaLetterJumpScope=0/1`（默认 0），双 WOW64 视图与既有非法值回退保持兼容。scope 下拉文案与设置 smoke 期望同步，不把动态范围固定描述为首字母。

## 最小接入位置

| 层 | 文件与用途 |
|---|---|
| 独立策略 | [NovaLetterJump.h](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJump.h>)：查找、循环、原码映射与失败回滚，算法只维护一份 |
| 服务端接入 | [RimeWithWeasel.cpp](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp>)：普通 Rime 处理前调用定位，已有 UI 交互清理定位标记 |
| 配置边界 | [NovaOptions.h](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaOptions.h>)：定位设置读写 64/32 位视图，不改其余注册表行为 |
| 焦点兼容 | [patch_letter_focus.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/win-setup/patch_letter_focus.py>)：6 处 Lua 焦点/生命周期适配，不改候选范围或 Space 分支 |
| 数据接入 | [package.sh](<F:/DSH/WorkSpace/nova-upstream-locator/nova/package.sh>)：仅在官方 SharedSupport 复制到打包数据后增加一次兼容脚本调用 |
| 界面 | [NovaSettingsWindow.cpp](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselDeployer/NovaSettingsWindow.cpp>)：沿用选项页、即时持久化与原有通知服务方式 |

焦点脚本不修改共享 nova-macos 源码；只处理生成的副本。它要求锚点唯一，重复执行幂等，遇上游不认识的结构整批拒绝且不先写部分文件。升级后应先复核六处适配，不用大范围文本替换掩盖冲突。

## 验证分层

### 2026-12-09 当前验收状态

- 主线程已确认官方基线 `37e3628a46896d6776471246630daf16d79a55ed` 为当前 HEAD 祖先；安装数据契约共 12 项，其中 3 项因 Win32 AUX/symlink 环境跳过，其余通过；打包与安装 smoke 脚本的 PowerShell parser 通过。这些是数据/静态证据。
- 本轮 x64/x86 route 用例矩阵、boundary Harness、core 与 focus 回归均通过：locator core 各 335 checks/0 failures；双候选集合 helper PASS；官方 Alt 转换各 8 checks passed；focus Python 各 7 tests passed。route 是用例矩阵，不是 unittest 的 7 tests。x86 boundary 的 Python 子进程曾被 360 以 WinError 5 拦截，重编后直接运行同一 x86 exe 通过。
- x64 隔离真实 Rime rime.dll：37,173 checks、0 failures；覆盖 wwufme mode0/1/2 与 Ctrl/Alt/Ctrl+Alt 的原码落点、音节焦点和同会话切换。运行使用隔离 shared data 与全新 user dir；一次缺失 nova_wx.dict.yaml 源文件日志后，确认加载已核验的预编译 shared data，因此不声称从词典源码完整重建。x86 仅完成 engine test 的 compile-only 编译检查，未运行 x86 Rime。
- 本次 [CI run 48233932238](https://github.com/hhuimie/nova-windows/actions/runs/48233932238) 的 source-tests、installer 及全部步骤均 success，覆盖 x64 生产回调/边界回归、x64/Win32 完整构建、构建出的 Rime 验证、打包、安装/settings smoke 与 artifact upload。
- [安装烟测收据](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-build-logs-48233932238-1/logs/install-smoke.json>) 为 passed：一次性 GitHub-hosted runner 静默安装退出码 0，核验 121 个数据文件、7 个原生二进制和 HKLM32 注册；服务退出码 0，无安装服务进程残留。未覆盖实际应用输入 UI、注销、重启或卸载。
- [设置烟测收据](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-build-logs-48233932238-1/logs/settings-ui-smoke.json>) 为 passed、369 checks，覆盖真实设置窗口、可见控件及客户区边界、下拉项、默认值、保存处理和重开持久化；不验证候选导航或视觉像素。本机没有安装/注册 IME。

已下载的[来源清单](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-1.0.5.10-locator-2fb519472f9481600659aa7ad70668fa2413adeb/BUILD-SOURCES.json>) 将新包绑定到源码提交 `2fb519472f9481600659aa7ad70668fa2413adeb` 与上述 CI run；最终交付目录 `output/ci-nova-1.0.5.10-locator` 已由交付代理整理并冻结。

| 产物字段 | 已核对值 |
|---|---|
| 安装包版本 / PE 版本 | `1.0.5.10-locator` / `1.0.5.10` |
| 安装包大小 | `164858226` bytes |
| 安装包 SHA-256 | `7db90e9e6554617776cac832be1452443c2086faaf090d719ff4b48be1db1955` |
| 来源清单 SHA-256 | `98cdc1cf0ec18b4145de0772d7cfefe4e29a1e4aeb5c83bd749e26a738a95197` |

### 历史本地验证（2026-12-08，不代表本轮重跑）

- 普通输入保护：[run_official_tsf_input_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_official_tsf_input_test.py>)从官方基线提取四个普通回调；剥离定位路由入口并规范化唯一keyboardInput=true来源标记后，其他普通路径逐字相同。VS2019 x64/x86通过 ni、重复Test、Real-only、真实nn/nnn及keyup场景。
- 混合派发：[run_letter_jump_tsf_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_test.py>)是当前优先runner，含真实回调与host model；本轮 x64/x86 已覆盖三种 modifier、三种 mode、两种 scope、混合回调顺序、Alt stale latch 与失效授权。不得将host model描述成真实应用验证。
- 注册/授权生命周期：[run_letter_jump_tsf_boundary_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_boundary_test.py>)提取注册、注销、授权与物理修饰键生产方法；本轮 x64/x86 已覆盖 focus/composition/context、mode 变更注册刷新、Preserve/Unpreserve 失败重试、dispatch debt 与 Alt stale latch。COM/键盘/IPC使用fake，不代表真实TSF宿主。
- 独立定位核心：x64/x86各 **273 checks / 0 failures**；官方Alt转换契约各 **8 checks passed**；Lua焦点脚本各 **7 tests passed**。
- 真实缓存Rime引擎的既有定位回归为 **34,641 checks / 0 failures**，覆盖五方案、三模式、焦点和40组Space不变行为；它验证定位算法，不代表本轮新TSF路由。
- 当时本地完整 Nova 构建未运行（机器工具链为 VS2019/v142 与 Windows SDK 10.0.19041，CI 使用 Windows 2022/v143 工具链）；当前提交的完整构建与 installer/settings smoke 已由上述 CI 通过。真实应用、菜单与物理键盘仍待用户复测；不在本机注册 IME。已发布的 1.0.5.9-locator 含快捷键泄漏 bug，不作新验收依据。
- 原生文件保留官方CRLF；git以cr-at-eol规则检查差异通过。

引擎测试数据在本工作区 .cache/locator-data：沿用已核验的官方静态数据，三份 Lua 从官方1.0.5.5载体重新提取为原始字节后仅应用6处补丁。载体 SHA-256：a033aeab654f9dfddfb2ebe20b62a828ec4a8b8669943a1686f377d79202c66f。测试运行时 DLL SHA-256：c1cd5f58f670dc18807659ad8ff9e70be9e86fdd5de906ef21a82254c7365784。

隔离维护阶段因官方载体未附词典源码产生一次 nova_wx.dict.yaml 缺失日志；已核对随后实际加载 shared/build 中的预编译词典，且表文件 SHA-256 未变。这次验证的是预编译词典下的引擎输入行为，不声称从词典源码完整重建。

上述本地验证没有把 DLL 注册到系统，也没有启动或重启日常 Nova 服务。其回调模型的边界为假的 COM/IPC 更新，本地引擎 DLL 为缓存构建；本次 CI 另行验证了从当前提交构建出的 Rime 与完整安装包。两类自动验证都不代表真实应用物理键盘验收，不能保证每个宿主。

## 当前待验收项

| 场景 | 验收结果 |
|---|---|
| wwufme：mode0 / scope0 动态集合 w/u/f/m/e，w 后循环 1/2 | x64/x86 route/core helper 与 x64 真实 Rime 落点回归通过；真实应用宿主待验 |
| wwufme：mode1 / scope0 动态集合 w/u/m，w 落在音节前 0 | x64/x86 route/core helper 与 x64 真实 Rime 落点回归通过；真实应用宿主待验 |
| wwufme：mode2 / scope0 动态集合 w/u/m，w 落在完整音节后 2 | x64/x86 route/core helper 与 x64 真实 Rime 落点回归通过；真实应用宿主待验 |
| wwufmeb：pending b 无候选覆盖 | x64/x86 route/core helper 验证 scope0 三模式均放行 b、scope1 吃键不移动；真实宿主待验 |
| 同一组词内 mode0↔mode1/2，无新候选数据 | x64/x86 route 与 boundary Harness 验证下一定位键即时更新 f/e 接管和 Preserve 注册；真实宿主待验 |
| Ctrl / Alt / Ctrl+Alt × 三种 mode × 两种 scope | x64/x86 route Harness 全矩阵通过；x64 真实 Rime 三修饰键×三 mode 落点通过；scope0 集合外放行、scope1 miss 吞键不移动；真实应用快捷键行为待安装后验收 |
| Ctrl+Z 且 z 在当前模式的候选可定位字母集合 | route Harness 验证 scope0 定位且消费；真实编辑器撤销行为待安装后验收 |
| scope=0：Ctrl+Z 且 z 不在当前模式的候选可定位字母集合 | route Harness 验证透传至应用；真实编辑器撤销行为待安装后验收 |
| scope=1：Ctrl+Z 且 z 无候选匹配 | x64/x86 route Harness 验证吃键且不调用引擎；真实编辑器行为待安装后验收 |
| 小写 Alt+W 命中定位集合 | route Harness 与 Rime 输入行为通过；Chrome 标签行为待安装后新进程实测 |
| scope=0集合外字母；Shift/Win/AltGr组合 | x64/x86 route Harness 验证放行；scope1字母miss仍吃键；真实宿主待验 |

TSF 不是全局抢键保证。新包 CI 与 GitHub-hosted 安装/settings smoke 已通过；Chrome/记事本物理按键和 Alt 系统边沿菜单仍待用户完全退出、重启新进程后复测。

## 重跑方式

在本分支仓库根目录的 VS Developer Prompt 中执行；x64/x86共用 build 路径时必须顺序执行。

~~~bat
python -B -I nova/tests/run_official_tsf_input_test.py
python -B -I nova/tests/run_letter_jump_tsf_test.py
python -B -I nova/tests/run_letter_jump_tsf_boundary_test.py
call nova\tests\run_letter_jump.bat
python -B -I nova/tests/run_letter_focus_tests.py
rem shared-data/user/runtime 都显式指定；user 必须为不存在的新目录
call nova\tests\run_letter_jump_engine.bat <shared-data> <fresh-user-dir> <runtime-dir>
~~~

真实引擎测试为 x64；runtime-dir 可直接包含 rime.dll，也可包含 output/rime.dll。若未完成官方依赖准备，显式设置 RIME_API_INCLUDE，或使用 runner 的只读相邻旧工作区头文件回退；完整构建机器应使用其构建输出的头文件及 DLL，不依赖旧 fork。

## 升级与交付边界

1. 本地独立提交按“定位核心/必要 Lua 接口与测试”和“设置 UI/文档”分开，不整包 cherry-pick 旧 fork。
2. 更新官方基线后，重放必要提交；官方已提供的能力应移除本地重复补丁，优先减少冲突面。
3. 保留官方普通输入链；若后续实测仍出现 nnii，先对照同一官方基线，不能用插件或字符时间窗消重掩盖原因。
4. 完整服务器/设置程序编译、安装及设置窗口控件/持久化 smoke 已在一次性 CI runner 通过；新安装包已构建并核验。Chrome/记事本物理键盘、快捷键归属和 Alt 菜单仍待用户复测，设置 smoke 不覆盖候选导航或视觉像素。
5. 源码提交 `2fb519472f9481600659aa7ad70668fa2413adeb` 与 run 48233932238 已绑定新包版本、SHA 和来源清单；按该产物交付，不以旧 fork/1.0.5.9 产物替代。本次仅更新两篇文档，不 commit/push、不触发新 CI，不在本机安装/注册输入法。
