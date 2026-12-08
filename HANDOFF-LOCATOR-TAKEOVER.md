# Nova 字母定位接管补丁：续作交接

更新：2026-12-08（Asia/Shanghai）
状态：**本工作区已实现窄范围 TSF 接管；x64/x86 普通输入、混合回调、注册授权、定位核心与焦点回归均通过。未完成完整主程序构建/安装与真实 Chrome/记事本宿主验收；没有在本机注册IME。**

## 1. 下一位代理先做什么

1. 检查本工作区最终暂存差异；实现和测试来源已做只读复核。
2. push `feat/letter-jump-upstream` 到Fork后，新的[主线安装器CI](<F:/DSH/WorkSpace/nova-upstream-locator/.github/workflows/nova-installer.yml>)会从该精确提交完整构建，并尝试生成唯一版本`1.0.5.9-locator`；只下载该run的exe、SHA256SUMS和BUILD-SOURCES.json。
3. 仅在CI与临时GitHub-hosted runner smoke通过后，把该构建artifact交用户；不要使用旧`1.0.5.8-custom`run或其他历史产物。
4. 请用户在新进程Chrome/记事本实测：Ctrl/Alt/Ctrl+Alt、左右修饰键、Alt菜单、AltGr、连击、长按、失焦/英文/关闭。
5. 将TSF fake COM回归与真实宿主结果分开记录；不得声称全局抢键或所有应用行为已验证。

## 2. 当前权威现场

| 项目 | 已核对状态 |
|---|---|
| 当前工作区 | F:/DSH/WorkSpace/nova-upstream-locator |
| 分支 | feat/letter-jump-upstream |
| HEAD | e92adff6a31268804532136f60d72375bc13181a |
| 官方基线 | nova @ 37e3628a46896d6776471246630daf16d79a55ed；官方默认分支叫 nova，用户称 main/主线 |
| 本地分层提交 | 992d32ec7756738779ba2fe323894c90f4d7af74：定位核心、焦点适配与测试；e92adff：设置与文档 |
| 本次交接前工作树 | 干净；这两个提交尚未推送，未为它们启动安装包 CI |
| TSF 当前状态 | WeaselTSF 已加入窄定位路由、Preserved逐项ownership与实时授权；改动尚未提交，x64/x86提取式测试通过 |
| 旧工作区 | F:/DSH/WorkSpace/nova-windows，feat/ctrl-letter-navigation @ 3d1d284ec1ceb316640d142eb719762dbb426780；旧现场保留 |

用户已明确：**忽略旧 CI，直接同步官方主线再加入字母定位。**本地旧 CI watcher 已终止并收齐，无相关运行中后台任务；不恢复旧包交付流程，不用旧 CI 绿色证明当前分支通过。

当前完整实现说明见[定位增量与维护边界](<F:/DSH/WorkSpace/nova-upstream-locator/LETTER-LOCATOR-PATCH.md>)。不要在原目录 reset、覆盖未提交文件或把新补丁直接叠到旧 fork。

## 3. 已完成并需要保住的功能

- 修饰键：Ctrl（默认）/ Alt / Ctrl+Alt / 关闭；仅未上屏中文组词时定位。
- 三模式：任意匹配字母后；音节首字母前（默认）；完整音节后。重复同字母向右查找并循环。
- 全拼与自然码/小鹤/微软/搜狗双拼按用户原码与内部映射定位，不拿内部自然码替代当前双拼编码。
- 设置只复用“选项”页两个下拉；仅定位两项配置使用双 WOW64 视图，其他设置不改。
- 音节前焦点有6处生成 Lua 生命周期适配，接入官方数据打包流水线；不改候选范围、排序、模型或 Space 提交分支。
- 隔音符已修：ni'ni 的 before 定位 0→3→0；ni' 尾随零编码隔音符可定位。只放宽全为隔音符的映射差额，不放行普通字母/空格尾缀。
- Space 沿用当前官方整句提交，定位不直接上屏。取消过的“焦点 Space 选首备选但不上屏”不要带回来。

## 4. 关键代码入口

| 入口 | 用途/注意点 |
|---|---|
| [定位核心](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJump.h>) | 单份查找/循环/坐标应用算法；不要在 TSF 再复制算法。内部 F20 是定位刷新，不是第二次物理输入 |
| [服务端接入:329–335](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp#L329-L335>) | 到达服务端的组合先调用 HandleLetterJump，其他事件走原 Rime；不是系统抢键保证 |
| [普通回调与Preserved路由](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp>) | 普通fallback逐字保留官方基线；仅注册成功且当前获授权时Preserved派发 |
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

- 仅在当前焦点的有效中文组词 context 注册已选修饰键的26个定位字母；逐GUID保存每个成功 PreserveKey 的ownership，不注册其他修饰键组。
- 授权与ownership分离：派发时重新核验逻辑 Rime composing、非ascii、键盘未禁用/关闭、focus context仍相同、线程焦点有效且未abort。abort后只允许当前焦点context的物理键路径传keyboardInput=true恢复授权；候选UI hover/page更新走默认false，不能复活旧状态。
- Preserved/Unpreserved逐项更新账本。失败保留成功项并标记重试；清理旧manager未成功时不切换到新manager。
- 合并左右Ctrl/Alt的当前物理状态；Shift、Win、AltGr或无效键盘状态不通过精确匹配。RightAlt+Ctrl作为AltGr保守拒绝，因此不承诺该物理组合可作Ctrl+Alt定位。
- 未使用全局键盘钩子、注入或辅助进程。TSF Preserved不是全局抢键权。

### 6.2 Test / Real / Preserved 单一处理归属

| 回调 | 处理规则 | 返回/副作用 |
|---|---|---|
| 普通非定位键 | 保持官方四个回调主体 | 官方Test/Real pending逻辑不变 |
| 当前配置的字母组合 Test/Real | 不调用Rime，等待Preserved owner | 返回未吃键；即使注册失败也透传应用，不回退普通Rime |
| 成功注册且实时授权的Preserved | 通过现有物理键转换器和IPC/Rime路径处理一次 | 只有这一路可能执行定位；清理旧普通pending |
| 未知GUID、失效授权、无对应ownership | 不转发定位 | 返回未吃键 |

故意让注册失败的快捷键透传应用。理由是普通Test会同步触发DoEditSession；如果Test先走Rime并在编辑响应中注册，随后同一输入的Preserved回调可能再定位一次。拒绝回退可关闭这个重复窗口，四个普通回调去掉路由入口后仍与官方基线逐字一致。

Preserved不提供按键消息号、lParam、keyup或重复标记，无法可靠合并同一物理键的重复通知与区分真实连击；实现不使用字符/时间缓存。每次有效Preserved通知按一次真实按键处理；宿主若对单一物理按下重复发同GUID通知，无法从TSF接口识别为重复回调。

### 6.3 Alt菜单

配置含Alt且当前定位获授权时，Alt按下会被吃掉，并记住该左右键身份；相同Alt的Real key-up即便授权随后失效也继续吃掉。配置Ctrl+Alt时，组词中的裸Alt也可能被吃掉，以覆盖Alt先按顺序并避免宿主菜单。AltGr仍透传。实际应用菜单/键盘布局行为仍须用户实测。

## 7. 必做回归矩阵

下表的混合顺序是用于证明实现不重放的显式模型场景，**不是声称 Windows 一定按这些顺序调用**。

| 用例 | 必须观察/断言 |
|---|---|
| 普通 ni，Test→Real，每次编辑更新推进模拟消息时间 | key-down 向服务端各一次，共2次，输入为ni；keyup另计，不把所有方向总调用数误写成2 |
| 普通重复 Test、Real-only、同tick真实nn、长按nnn | 不重复发送；真实第二键/长按重复不被折叠 |
| 定位 Test→Real、仅 Preserved | 各有效键定位一次；有明确消费结果，不能全拒绝通过 |
| Test→Preserved→Real、Preserved→Test→Real、Test→Real→Preserved | 同一逻辑物理键不再次转发/跳两格，返回结果一致 |
| 重复 Test/Preserved、重复按下/释放交错 | 同一次混合回调只派发一次；每次有效Preserved通知视为一次物理重复。重复同GUID通知是否属于同一物理键不可辨识，不做时间合并 |
| 有效无匹配、英文/关闭/无组合、陌生GUID | 有效定位无匹配不改文本/光标；不适用组合不误吃，不向引擎伪造字母 |
| 失焦/新context/abort/停用/设置切换后到达旧回调 | 旧context不再获授权，新按键不被旧缓存吞掉 |
| 注册/注销部分失败、manager变化 | ownership账本与授权分离；失败不允许stale转发或漏注销 |
| 左右Ctrl/Alt、Shift/Win额外状态、AltGr、两种CtrlAlt按序 | 精确匹配，key-up及Alt菜单/焦点不回归；不能只用固定mask测试替代真实输入 |
| 五布局×三模式、隔音符、定位后/翻页后Space | 保持已有定位/焦点/整句提交，不引入候选范围补丁 |

测试要求：提取实际生产方法/实际新增helper，不另写一套去重算法冒充生产；在清楚声明的 COM/IPC 边界使用 fake；assert 不受 CL/_CL_/NDEBUG 绕过。对同键重复转发、移除授权门控、误合并真实重复等关键错误做生成副本 mutation 见红，不能改生产文件造证据。

### 7.1 普通回调契约与新增接管测试

[run_official_tsf_input_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_official_tsf_input_test.py>)不再声称整个KeyEventSink文件未变；它从官方基线取四个回调，剥除定位路由入口并把唯一keyboardInput来源标记规范化后，逐字比对其余普通路径，再编译实际回调方法。

[run_letter_jump_tsf_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_test.py>)提取实际Test/Real/Preserved和路由函数，覆盖三种混合次序、Alt/Alt+Ctrl、未注册透传、物理重复、失效授权，并在生成副本移除授权条件，要求负向变异失败。

[run_letter_jump_tsf_boundary_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_boundary_test.py>)提取实际modifier、授权、注册、注销及manager切换方法；COM和键盘状态使用fake边界。三者均以`/W4 /WX /UNDEBUG`编译；测试不是完整DLL或宿主证明。

## 8. 已有验证，可复用但不能外推

- VS2019 x64/x86普通输入runner通过：官方四个回调去掉窄路由入口后逐字等于官方基线；Test/Real ni、重复Test、Real-only、真实nn/nnn及keyup按原契约工作。
- x64/x86混合派发runner通过：Test→Preserved→Real、Preserved→Test→Real、Test→Real→Preserved；Alt与Ctrl+Alt各只派发一次；真实重复分别处理；注册失败透传应用；删除授权门控的生成副本失败。
- x64/x86注册生命周期runner通过：只注册所选26键；实时focus/组合/ASCII/disabled/open/context授权；逐项Preserve/Unpreserve失败可重试；manager清理未完成时不切换；左右Ctrl/Alt、Shift、Win、AltGr和GetKeyboardState失败按边界拒绝；停用清理Alt配对状态。全部测试使用声明的fake COM/键盘/IPC边界。
- 定位核心各273 checks/0 failures；Alt转换8 checks passed；Lua焦点Python 7 tests passed。
- 既有缓存Rime DLL/隔离用户目录测试为34,641 checks/0 failures，含40组Space行为；这是既有引擎证据，不是本轮完整构建。
- 完整主程序构建未运行：本机为VS2019/MSVC v142和Windows SDK 10.0.19041；官方完整流程要求VS2022/v143、SDK 10.0.22621、Boost及检出的librime/plum子模块，本地缺少这些依赖。没有安装包、TSF真实宿主或Chrome/记事本键盘验收。

## 9. 安全重跑与后续验收

在 VS2019 Developer Command Prompt 中分别启动x64、x86环境执行；同一build目录不能并行：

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

1. 在满足官方依赖的可丢弃环境做完整TSF/服务端/设置构建与smoke，并将产物绑定当前接管提交。当前机器条件不足，不以旧CI替代。
2. 用户在新进程Chrome/记事本实测组词定位、非组词/英文/关闭恢复应用、Alt菜单、左右修饰键、AltGr、连击及长按。
3. 未完成上述实测前，不声称全局抢键或所有应用已解决。不得在开发机日常profile安装/注册IME。

## 10. 排除项与交接状态

- 不恢复“不相关候选混入”修复，不切Supernova，不迁移/搭建插件框架，不重写普通输入状态机。
- 不默认新增逐键日志；如后续诊断确需opt-in，仅记录匿名类别/状态/调用计数，禁止具体字母、输入、候选、上屏文字；历史用户ZIP不得提交或发布。
- 旧4个原生trace文件未集成、不属于当前分支；不要顺手引入。
- 当前工作树含尚未提交的接管实现与回归测试；x64/x86本地提取回归已通过。完整原生构建和真实宿主验收仍待完成；既有34,641引擎测试及旧CI不等价于这两项验收。
