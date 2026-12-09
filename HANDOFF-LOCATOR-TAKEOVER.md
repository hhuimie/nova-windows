# Nova 字母定位接管补丁：续作交接

> **2026-12-09 下午新结论（先读）：① 本机定位修饰键实测是 Ctrl(4) 而不是 Alt(8)**（注册表 HKCU\Software\Nova 两视图一致 + 设置界面显示「Ctrl（默认）」），因此 Alt+字母从来不是定位组合，记事本弹菜单是**配置导致的必然结果**；安装器/界面不存在把 Alt 写成 Ctrl 的缺陷。② 真实宿主**没有定位专用日志**（LogLevel 未开、nova_ui.log 按设计不含定位信息、glog 只记属性名），取证缺口已确认。③ 顺带查出**宿主被 Nova 打死**的真实故障：WeaselUI/d2d.cpp 的 D2D1_DEBUG_LEVEL_INFORMATION 把 D2D 调试层拉进宿主，候选窗体绘制时 DebugBreak 直接终止宿主进程（Notepad2 在候选窗体弹出后 3.6 秒被杀），已用最小探针复现同一异常码。④ 用户新规格：**有候选框时定位快捷键完全归输入法**（修饰键边沿与字母都不下发应用），已实现并双架构回归通过。⑤ 本机设置已改为 修饰键=Alt(8)、接管范围=全部 A-Z(1)。新包 **1.0.5.11-locator** 待 CI 出包后交付。
> **最新实测反馈（2026-12-09）：用户测试 1.0.5.10 后，记事本 Alt 仍有问题，Ctrl+Z 在部分应用仍有问题。真实宿主未通过；CI 成功不代表故障已修复。未新增 TSF 定位专用日志。新会话请优先读[真实宿主失败交接](<HANDOFF-LOCATOR-HOST-FAILURE.md>)。**

更新：2026-12-09（Asia/Shanghai）
状态：**本轮动态接管与快捷键泄漏修复已在源码提交 2fb519472f9481600659aa7ad70668fa2413adeb 完成本地验收及 CI。run 48233932238 全部 success，含 x64/Win32 构建、构建出的 Rime 验证、installer/settings smoke 与产物上传；1.0.5.10-locator / PE 1.0.5.10 已下载并核验来源与哈希。旧版 1.0.5.9 含快捷键泄漏 bug，不是本轮结果。Chrome/记事本物理键盘与 Alt 系统边沿菜单仍待用户复测；没有在本机安装/注册 IME。**

## 1. 下一位代理先做什么

1. 本轮源码已提交、推送并冻结于 `2fb519472f9481600659aa7ad70668fa2413adeb`；本地回归与本次 CI 已通过，不再等待提交或新包构建。
2. [主线安装器 CI run 48233932238](https://github.com/hhuimie/nova-windows/actions/runs/48233932238) 的 source-tests、installer 及全部步骤均 success；x64/Win32 构建、构建出的 Rime 验证、安装/settings smoke、artifact upload 全部通过。
3. 新包版本、SHA 与来源已核对，见第 8 节；最终交付目录 `output/ci-nova-1.0.5.10-locator` 已由交付代理整理并冻结。旧 `1.0.5.9-locator` 含已知快捷键泄漏 bug，严禁作为修复验收或新交付证据。
4. 请用户完全退出并重启 Chrome/记事本后复测小写 Alt+W 命中定位不能关闭标签，并覆盖 Ctrl+Z 含/不含 z、范围外恢复撤销、Shift/Win/AltGr 不误拦；按第 6.1 节的模式矩阵复测 wwufme、尾 pending b 与同一组词内的即时模式切换。
5. fake COM回归与真实宿主结果分开记录；不得声称全局抢键或所有应用行为已验证。

## 2. 当前权威现场

| 项目 | 已核对状态 |
|---|---|
| 当前工作区 | F:/DSH/WorkSpace/nova-upstream-locator |
| 分支 | feat/letter-jump-upstream |
| 本轮开始 HEAD | dd71c316135c720a737715abdb09ea6b60449406（历史起点） |
| 官方基线 | nova @ 37e3628a46896d6776471246630daf16d79a55ed；官方默认分支叫 nova，用户称 main/主线 |
| 本地分层提交 | 992d32ec7756738779ba2fe323894c90f4d7af74：定位核心、焦点适配与测试；e92adff：设置与文档 |
| 当前源码 HEAD | 2fb519472f9481600659aa7ad70668fa2413adeb；已提交、推送并通过 run 48233932238，来源清单绑定同一 HEAD/run；本次仅更新文档 |
| TSF 当前状态 | 生产回调、Alt stale latch 和动态候选集合已冻结；x64/x86 route、boundary、core、focus 回归及 x64 真实 Rime 通过；真实 Windows 宿主未测 |
| 旧工作区 | F:/DSH/WorkSpace/nova-windows，feat/ctrl-letter-navigation @ 3d1d284ec1ceb316640d142eb719762dbb426780；旧现场保留 |

用户已明确：**忽略旧 CI，直接同步官方主线再加入字母定位。**本地旧 CI watcher 已终止并收齐，无相关运行中后台任务；不恢复旧包交付流程，不用旧 CI 绿色证明当前分支通过。

当前完整实现说明见[定位增量与维护边界](<F:/DSH/WorkSpace/nova-upstream-locator/LETTER-LOCATOR-PATCH.md>)。不要在原目录 reset、覆盖未提交文件或把新补丁直接叠到旧 fork。

## 3. 已完成并需要保住的功能

- 修饰键：Ctrl（默认）/ Alt / Ctrl+Alt / 关闭；仅未上屏中文组词时定位。
- 三模式：任意匹配字母后；音节首字母前（默认）；完整音节后。重复同字母向右查找并循环。
- 全拼与自然码/小鹤/微软/搜狗双拼按用户原码与内部映射定位，不拿内部自然码替代当前双拼编码。
- 设置复用“选项”页修饰键、定位方式、接管范围三个下拉；定位设置使用双 WOW64 视图，其他设置不改。
- 音节前焦点有6处生成 Lua 生命周期适配，接入官方数据打包流水线；不改候选范围、排序、模型或 Space 提交分支。
- 隔音符已修：ni'ni 的 before 定位 0→3→0；ni' 尾随零编码隔音符可定位。只放宽全为隔音符的映射差额，不放行普通字母/空格尾缀。
- Space 沿用当前官方整句提交，定位不直接上屏。取消过的“焦点 Space 选首备选但不上屏”不要带回来。

## 4. 关键代码入口

| 入口 | 用途/注意点 |
|---|---|
| [定位核心](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJump.h>) | 单份查找/循环/坐标应用算法；不要在 TSF 再复制算法。内部 F20 是定位刷新，不是第二次物理输入 |
| [服务端接入:329–335](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp#L329-L335>) | 到达服务端的组合先调用 HandleLetterJump，其他事件走原 Rime；不是系统抢键保证 |
| [普通回调与Preserved路由](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp>) | 普通fallback保留官方输入契约；定位由Test/Real/Preserved单一归属路由派发，不依赖注册成功才消费 |
| [ownership/授权策略](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJumpTSF.h>) | 修饰键精确匹配；注册ownership、焦点/组合授权分离 |
| [注册与生命周期](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/WeaselTSF.cpp>) / [context/focus](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/ThreadMgrEventSink.cpp>) / [编辑状态](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/EditSession.cpp>) / [组合/模式切换](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/Composition.cpp>) | 停用、焦点、composition、ASCII/键盘开关均刷新授权和注册；失败保留账本并重试 |
| [定位设置](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaOptions.h#L245-L299>) | IBus 修饰键值0/4/8/12；TSF 原生 flags 不同，不能直接复用数值 |
| [原生转换器](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEvent.cpp>) | 官方 VK_MENU（含 extended）映射 Alt_L；目前不发布 Win 高位到 Rime mask，不能只凭引擎 mask 承诺排除 Win+组合 |

## 5. 旧版可借鉴什么，不能直接搬什么

旧版[注册/授权逻辑](<F:/DSH/WorkSpace/nova-windows/WeaselTSF/KeyEventSink.cpp#L377-L445>)、[保留键派发](<F:/DSH/WorkSpace/nova-windows/WeaselTSF/KeyEventSink.cpp#L297-L348>)已实现选中修饰键的26字母注册、focus/组合/英文/禁用门控与注册失败账本。它们是参考，不代表真实宿主已验收。

旧版把普通输入也改成通用 _HandleKeyEvent。Test 已发送到引擎，编辑会话若取走其他消息改变 GetMessageTime，Real 的严格时间匹配失败会再次发送；曾在模型中复现 ni→nnii。旧热修复 e60b0b0 已放宽 ordinary Test→Real 时间条件，但本分支**没有携带那套结构，也不需要先搬进来再修**。

必须记住：GetMessageTime 不是时间流逝自动增加；需要线程提取了新消息。已确认的是可达代码条件及模拟红绿，未证实用户机器恰好走了该条件。既有[旧版回归收据](<F:/DSH/WorkSpace/nova-windows/build/tsf-preserved-key/receipt-dup-summary.json>)仅作历史证据。

## 6. 已实现的接管归属与限制

### 6.1 注册与授权

- 定位授权以当前焦点中文组词 context 为前提；默认 scope=0 只接管当前定位方式允许的候选原码字母：mode0 取全部字母，mode1/2 仅取音节原码首字母，详见下表。scope=1 可选全 A–Z。逐项登记 ownership 与实时授权；注册/派发必须保持一致归属，不能让命中按键落入应用。
- 授权与ownership分离：派发时重新核验逻辑 Rime composing、非ascii、键盘未禁用/关闭、focus context仍相同、线程焦点有效且未abort。abort后只允许当前焦点context的物理键路径传keyboardInput=true恢复授权；候选UI hover/page更新走默认false，不能复活旧状态。
- Preserved/Unpreserved逐项更新账本。失败保留成功项并标记重试；清理旧manager未成功时不切换到新manager。
- 合并左右Ctrl/Alt的当前物理状态；Shift、Win、AltGr或无效键盘状态不通过精确匹配。RightAlt+Ctrl作为AltGr保守拒绝，因此不承诺该物理组合可作Ctrl+Alt定位。
- 未使用全局键盘钩子、注入或辅助进程。TSF Preserved不是全局抢键权。

动态集合只取当前候选半开范围 `[start,end)` 内的小写原码字母，不把范围外尾码或大写字母转成可定位字母。mode1/2 只取完整音节的首原码字母；`wwufme` 的 `f/e` 不在这两种模式的动态集合中。以小鹤原码 `wwufme` 的候选原码块 `ww / uf / me` 为例，集合去重但保留现有重复定位循环：

| 定位方式（mode） | scope=0：当前候选可定位字母（默认） | scope=1：全部 A–Z |
|---|---|---|
| 0 任意字母 | 候选原码中的所有字母：`w/u/f/m/e`；定位到匹配字母后，连续按 w 在 1/2 循环 | 全 26 字母；有匹配才定位，无匹配也吞键且不移动 |
| 1 音节前（默认） | 仅音节原码首字母：`w/u/m`；按 w 定位到音节前 0 | 全 26 字母；无首字母匹配也吞键且不移动 |
| 2 整个音节后 | 仅音节原码首字母：`w/u/m`；按 w 定位到完整音节后 2 | 全 26 字母；无首字母匹配也吞键且不移动 |

`wwufmeb` 的尾 `b` 尚未被候选树覆盖，是 pending 尾码，不能当成候选或加入 scope=0 集合；scope=1 仍接管该字母，未命中时吞键但不改变文本/光标。

切换 mode 必须对当前未上屏组词即时生效：同一份候选数据从 0→1/2 时，下一次定位按键即释放 `f/e`；从 1/2→0 时即接管 `f/e`。不能要求再打普通字母、刷新候选或重启宿主；注册、Test/Real、Preserved 与派发必须使用同一当前模式集合。已接管按键的消费债务仍遵守原有生命周期。

设置数值与注册表兼容保持不变：`NovaLetterJumpMode=0/1/2`、`NovaLetterJumpScope=0/1`，默认 mode=1、scope=0，仍共用 64/32 位视图。范围下拉用“当前候选可定位字母”，避免把 mode0 错说成只认首字母。

### 6.2 Test / Real / Preserved 单一处理归属

| 回调 | 处理规则 | 返回/副作用 |
|---|---|---|
| 普通非定位键 | 保持官方普通输入路径 | Test/Real 仅按官方输入契约派发 |
| 当前配置且动态范围内的定位组合 | 由单一归属路由处理 | 命中快捷键必须被消费，不能泄漏给应用；同一逻辑按键只定位一次 |
| scope=0 动态集合外的字母 | 不当作定位快捷键 | 保持正常应用/输入行为（含正常undo）；scope=1字母miss仍吃键 |
| scope=1 全 A–Z 且无候选匹配 | 仍接管该组合 | 吃键但无定位，不改变文本/光标，不触发应用快捷键（含undo） |
| 失焦、非组词、英文/关闭、Shift/Win/AltGr | 不授权定位 | 不误拦截；已接管字母的阶段/释放消费债务不因授权失效而丢失 |

旧版`1.0.5.9-locator`已发布并含可达快捷键泄漏缺陷，不能用其表现或CI记录作为本轮修复结果。本地 x64/x86 route/boundary/core/focus 回归均通过；x64 隔离真实 Rime 为 37,173 checks、0 failures。真实 TSF 宿主、安装后 Chrome/记事本物理按键仍待新包验收。

Preserved不提供按键消息号、lParam、keyup或重复标记，无法可靠合并同一物理键的重复通知与区分真实连击；实现不使用字符/时间缓存。每次有效Preserved通知按一次真实按键处理；宿主若对单一物理按下重复发同GUID通知，无法从TSF接口识别为重复回调。

### 6.3 Alt菜单

最终 Alt 策略：Alt 本身的 down/up 均返回 FALSE，并旁路普通 Rime；只有命中字母按定位归属返回 TRUE。已接管字母的阶段/释放消费债务须保留。默认 scope=0 只接管当前模式对应的候选可定位字母（mode0 全部原码字母，mode1/2 音节原码首字母），集合外恢复应用行为；Shift、Win、AltGr 不得误拦。模型中命中字母被消费不等于整段 Alt 系统边沿对应用不可见，更不能据此声称菜单已经解决。Chrome/记事本中小写 Alt+W、菜单、左右修饰键和 Alt 提前释放仍须完全退出重启后的真实键盘验收；TSF不是全局抢键保证。

## 7. 必做回归矩阵

下表的混合顺序是用于证明实现不重放的显式模型场景，**不是声称 Windows 一定按这些顺序调用**。

| 用例 | 必须观察/断言 |
|---|---|
| 普通 ni，Test→Real，每次编辑更新推进模拟消息时间 | key-down 向服务端各一次，共2次，输入为ni；keyup另计，不把所有方向总调用数误写成2 |
| 普通重复 Test、Real-only、同tick真实nn、长按nnn | 不重复发送；真实第二键/长按重复不被折叠 |
| 定位 Test/Real/Preserved 各种入口顺序 | x64/x86 route runner 已覆盖三种混合顺序；命中只派发一次且应用不收到该按键 |
| Test→Preserved→Real、Preserved→Test→Real、Test→Real→Preserved | 同一逻辑物理键不再次转发/跳两格，返回结果一致 |
| 重复 Test/Preserved、重复按下/释放交错 | x64/x86 route runner 已覆盖；每次有效Preserved通知按一次物理输入处理。重复同GUID通知是否属于同一物理键不可辨识，不做时间合并 |
| 有效无匹配、英文/关闭/无组合、陌生GUID | 有效定位无匹配不改文本/光标；不适用组合不误吃，不向引擎伪造字母 |
| 失焦/新context/abort/停用/设置切换后到达旧回调 | 旧context不再获授权，新按键不被旧缓存吞掉 |
| 注册/注销部分失败、manager变化 | ownership账本与授权分离；失败不允许stale转发或漏注销 |
| 左右Ctrl/Alt、Shift/Win额外状态、AltGr、两种CtrlAlt按序 | 精确匹配，key-up及Alt菜单/焦点不回归；不能只用固定mask测试替代真实输入 |
| wwufme 三模式 × 两种 scope | x64/x86 路由 Harness 覆盖动态集合、命中只派发一次及 miss 吞键/放行；x64 真实 Rime 验证 mode0/1/2 原码落点；真实宿主待新包验收 |
| wwufmeb 尾 pending b | b 不作为候选，不加入 scope=0；scope=1 吃键且不移动 |
| 同一组词内切换 mode 0↔1/2，无新候选数据 | 下一定位键即时改用新集合；f/e 的接管随模式切换，Test/Real/Preserved/派发一致 |
| Ctrl / Alt / Ctrl+Alt × 三种 mode × 两种 scope | x64/x86 路由 Harness 全矩阵通过；x64 真实 Rime 对三修饰键×三 mode 的原码落点通过；scope0 集合外放行、scope1 miss 吞键不移动；实际应用快捷键行为待安装后物理验收 |
| Ctrl+Z 且当前模式的候选可定位字母集合含 z | 执行字母定位，不能触发撤销 |
| scope=0：Ctrl+Z 且当前模式的候选可定位字母集合不含 z | 不拦截，应用正常撤销 |
| scope=1 且 z 无候选匹配 | 吃键、无定位、不改变文本/光标，不能触发应用undo |
| Chrome 小写 Alt+W 命中定位集合 | 只定位且吃键，不能关闭当前标签 |
| scope=0 集合外字母；Shift/Win/AltGr 组合 | 正常放行，不触发定位；scope=1的字母miss不属于放行项 |
| 五布局×三模式、隔音符、定位后/翻页后Space | 保持已有定位/焦点/整句提交，不引入候选范围补丁；仍按独立场景验收 |

测试要求：提取实际生产方法/实际新增helper，不另写一套去重算法冒充生产；在清楚声明的 COM/IPC 边界使用 fake；assert 不受 CL/_CL_/NDEBUG 绕过。对同键重复转发、移除授权门控、误合并真实重复等关键错误做生成副本 mutation 见红，不能改生产文件造证据。

### 7.1 普通回调契约与新增接管测试

[run_official_tsf_input_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_official_tsf_input_test.py>)不再声称整个KeyEventSink文件未变；它从官方基线取四个回调，剥除定位路由入口并把唯一keyboardInput来源标记规范化后，逐字比对其余普通路径，再编译实际回调方法。

[run_letter_jump_tsf_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_test.py>)是当前优先使用的真实回调与host-model runner；覆盖 Ctrl/Alt/Ctrl+Alt × mode0/1/2 × scope0/1、混合回调顺序、Alt stale latch、派发去重和失效授权。不要引用重复且有问题的`run_letter_jump_host_route_test.py`；Preserved 注册/授权边界由[run_letter_jump_tsf_boundary_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_boundary_test.py>)覆盖。fake runner 不等于真实宿主验收。

[run_letter_jump_tsf_boundary_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_boundary_test.py>)提取实际modifier、授权、注册、注销及manager切换方法；COM和键盘状态使用fake边界。三者均以`/W4 /WX /UNDEBUG`编译；测试不是完整DLL或宿主证明。

## 8. 验证分层：当前结果与历史记录

### 2026-12-09 当前验收状态

- 官方基线 `37e3628a46896d6776471246630daf16d79a55ed` 是当前 HEAD 祖先。安装数据契约 12 项中 3 项因 Win32 AUX/symlink 环境跳过，其余通过；打包、安装与设置 smoke 的 PowerShell parser 通过。这些是数据/静态证据。
- x64 与 x86 完整本地回归：route 用例矩阵与 boundary Harness 均通过；locator core 各 335 checks、0 failures；双候选集合 helper PASS；官方 Alt 转换各 8 checks passed；focus Python 各 7 tests passed。route 是用例矩阵，不是 unittest 的 7 tests。x86 boundary 首次由 Python 启动子进程遭 360 `WinError 5`，重编并直接运行同一架构 exe 后通过。
- 隔离真实 Rime `rime.dll` x64：37,173 checks、0 failures；覆盖 `wwufme` mode0/1/2 与 Ctrl/Alt/Ctrl+Alt 的落点、音节焦点和同会话切换。日志提示缺失 `nova_wx.dict.yaml` 源文件，但随后加载已核对的预编译 shared data；没有声称从词典源码完整重建。x86 完成 engine test 编译检查，未运行 x86 Rime。
- 本次 CI 完整构建、构建出的 Rime 验证和安装/settings smoke 全部通过。[安装烟测收据](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-build-logs-48233932238-1/logs/install-smoke.json>) 为 passed：一次性 GitHub-hosted runner 静默安装退出码 0，核验 121 个数据文件、7 个原生二进制及 HKLM32 注册；服务退出码 0，无安装服务进程残留。未覆盖实际应用输入 UI、注销、重启或卸载。
- [设置烟测收据](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-build-logs-48233932238-1/logs/settings-ui-smoke.json>) 为 passed、369 checks，覆盖真实设置窗口、可见控件及客户区边界、下拉项、默认值、保存处理和重开持久化；不验证候选导航或视觉像素。没有在本机安装/注册 IME；Chrome/记事本物理键盘及 Alt 系统边沿菜单仍待用户复测，自动回调模型不能保证每个宿主。

本次已下载的[来源清单](<F:/DSH/WorkSpace/nova-upstream-locator/.cache/ci-48233932238-download/Nova-1.0.5.10-locator-2fb519472f9481600659aa7ad70668fa2413adeb/BUILD-SOURCES.json>) 绑定上述源码 HEAD 与 CI run，安装包和清单哈希与安装收据一致：

| 产物字段 | 已核对值 |
|---|---|
| 安装包版本 / PE 版本 | `1.0.5.10-locator` / `1.0.5.10` |
| 安装包大小 | `164858226` bytes |
| 安装包 SHA-256 | `7db90e9e6554617776cac832be1452443c2086faaf090d719ff4b48be1db1955` |
| 来源清单 SHA-256 | `98cdc1cf0ec18b4145de0772d7cfefe4e29a1e4aeb5c83bd749e26a738a95197` |

以下为历史记录，不是本轮重跑结果：

- VS2019 x64/x86普通输入runner通过：官方四个回调去掉窄路由入口后逐字等于官方基线；Test/Real ni、重复Test、Real-only、真实nn/nnn及keyup按原契约工作。
- 旧记录中的混合派发和注册生命周期结果仍属历史；其中“注册失败透传应用”和“注册26键”已过时。本轮更新结果见上方；fake COM/键盘/IPC 证据不等于真实 Windows 宿主验收。
- 定位核心各273 checks/0 failures；Alt转换8 checks passed；Lua焦点Python 7 tests passed。
- 既有缓存Rime DLL/隔离用户目录测试为34,641 checks/0 failures，含40组Space行为；这是既有引擎证据，不是本轮完整构建。
- 完整主程序构建未运行：本机为VS2019/MSVC v142和Windows SDK 10.0.19041；官方完整流程要求VS2022/v143、SDK 10.0.22621、Boost及检出的librime/plum子模块，本地缺少这些依赖。没有安装包、TSF真实宿主或Chrome/记事本键盘验收。

## 9. 安全重跑与后续验收

VS2019 Developer Command Prompt 可运行这些历史回归；当前实现结果由主线程确认。x64/x86共用build目录时顺序执行：

~~~bat
python -B -I nova/tests/run_official_tsf_input_test.py
python -B -I nova/tests/run_letter_jump_tsf_test.py
python -B -I nova/tests/run_letter_jump_tsf_boundary_test.py
call nova\tests\run_letter_jump.bat
python -B -I nova/tests/run_letter_focus_tests.py
~~~

旧的引擎runner另需明确的shared-data、全新user目录和匹配runtime；不得指向日常用户数据。

[引擎runner](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_engine.bat>)可显式设 RIME_API_INCLUDE；runtime可直接含rime.dll或含output子目录。当前隔离数据在本工作区.cache/locator-data，三份Lua从核验过的官方载体恢复后只应用6处补丁；参考缓存runtime在旧工作区.cache/rime-preflight。未来完整构建使用自身匹配的头文件与DLL，不把旧fork二进制当新源码产物。

剩余验收：

1. 用户在新进程 Chrome/记事本实测组词定位、非组词/英文/关闭恢复应用、Alt 菜单、左右修饰键、AltGr、连击及长按；完整构建与 GitHub-hosted smoke 已由上述 CI 完成。
2. 未完成上述实测前，不声称全局抢键或所有应用已解决。不得在开发机日常 profile 安装/注册 IME。

## 10. 排除项与交接状态

- 不恢复“不相关候选混入”修复，不切Supernova，不迁移/搭建插件框架，不重写普通输入状态机。
- 不默认新增逐键日志；如后续诊断确需opt-in，仅记录匿名类别/状态/调用计数，禁止具体字母、输入、候选、上屏文字；历史用户ZIP不得提交或发布。
- 旧4个原生trace文件未集成、不属于当前分支；不要顺手引入。
- 本轮源码改动限于接管实现、设置、测试和 1.0.5.10-locator CI；不包含 `output/ci-nova-1.0.5.9-locator/`。本地双架构与 x64 真实 Rime 已验收；精确提交及远端 CI 安装/settings smoke 全部完成，产物已下载核验。仅真实宿主物理键盘和 Alt 菜单仍待用户复测；本次收尾只更新两篇文档。
