# 官方主线 + 独立字母定位补丁

> **当前阶段：**定位增量与窄范围TSF接管均已实现；x64/x86 fake边界回归通过。完整主程序构建、安装/设置smoke及真实Chrome/记事本键盘验收仍待完成。详细实现和重跑见[接管与防重复交接](<F:/DSH/WorkSpace/nova-upstream-locator/HANDOFF-LOCATOR-TAKEOVER.md>)。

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
- 设置入口为“设置 → 选项 → 字母定位”，仅新增两个下拉，不复制旧 fork 的独立页/重复入口。

**宿主限制：**这里只处理已经由TSF送达并成功注册的组合。Chrome插件、系统及应用菜单仍可能先截走Ctrl/Alt。TSF Preserved不是全局抢键；Ctrl+RightAlt按AltGr处理并透传。中文组词时配置含Alt会配对消费Alt按下/释放，Ctrl+Alt配置也可能消费裸Alt以覆盖Alt先按顺序。真实菜单和左右修饰键行为仍需宿主验收。普通四回调主体保持官方代码，前置定位路由有独立测试契约。

## 最小接入位置

| 层 | 文件与用途 |
|---|---|
| 独立策略 | [NovaLetterJump.h](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJump.h>)：查找、循环、原码映射与失败回滚，算法只维护一份 |
| 服务端接入 | [RimeWithWeasel.cpp](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp>)：普通 Rime 处理前调用定位，已有 UI 交互清理定位标记 |
| 配置边界 | [NovaOptions.h](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaOptions.h>)：仅两项定位设置读写 64/32 位视图，不改其余注册表行为 |
| 焦点兼容 | [patch_letter_focus.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/win-setup/patch_letter_focus.py>)：6 处 Lua 焦点/生命周期适配，不改候选范围或 Space 分支 |
| 数据接入 | [package.sh](<F:/DSH/WorkSpace/nova-upstream-locator/nova/package.sh>)：仅在官方 SharedSupport 复制到打包数据后增加一次兼容脚本调用 |
| 界面 | [NovaSettingsWindow.cpp](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselDeployer/NovaSettingsWindow.cpp>)：沿用选项页、即时持久化与原有通知服务方式 |

焦点脚本不修改共享 nova-macos 源码；只处理生成的副本。它要求锚点唯一，重复执行幂等，遇上游不认识的结构整批拒绝且不先写部分文件。升级后应先复核六处适配，不用大范围文本替换掩盖冲突。

## 本地验证（2026-12-08）

- 普通输入保护：[run_official_tsf_input_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_official_tsf_input_test.py>)从官方基线提取四个普通回调；剥离定位路由入口并规范化唯一keyboardInput=true来源标记后，其他普通路径逐字相同。VS2019 x64/x86通过 ni、重复Test、Real-only、真实nn/nnn及keyup场景。
- 混合派发：[run_letter_jump_tsf_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_test.py>)提取真实四回调、路由函数、Preserved函数及策略；x64/x86覆盖 Test→Preserved→Real、Preserved→Test→Real、Test→Real→Preserved、Alt和Ctrl+Alt、失败注册透传、额外Shift拒绝、真实重复各派发一次、Alt授权变化后仍配对消费释放。移除授权条件的生成副本会按预期失败。
- 注册/授权生命周期：[run_letter_jump_tsf_boundary_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_letter_jump_tsf_boundary_test.py>)提取实际注册、注销、授权与物理修饰键生产方法；x64/x86验证仅当前修饰键26项、焦点/中文/ASCII/禁用/关闭/context门控、部分失败重试、旧manager清理、左右Ctrl/Alt、Shift/Win/AltGr及停用清理Alt状态。COM、键盘、IPC边界使用fake，不是TSF真实宿主测试。
- 独立定位核心：x64/x86各 **273 checks / 0 failures**；官方Alt转换契约各 **8 checks passed**；Lua焦点脚本各 **7 tests passed**。
- 真实缓存Rime引擎的既有定位回归为 **34,641 checks / 0 failures**，覆盖五方案、三模式、焦点和40组Space不变行为；它验证定位算法，不代表本轮新TSF路由。
- 完整Nova构建尚未运行：本机只有VS2019/MSVC v142与Windows SDK 10.0.19041；官方流程要求VS2022/v143、SDK 10.0.22621、Boost和检出的librime/plum子模块，本仓库对应依赖缺失。为本主线派生提交新增[独立installer CI](<F:/DSH/WorkSpace/nova-upstream-locator/.github/workflows/nova-installer.yml>)，目标包版本为1.0.5.9-locator；CI尚未触发/验证。真实应用/菜单/物理键盘和用户profile未测试；不在本机注册IME。
- 原生文件保留官方CRLF；git以cr-at-eol规则检查差异通过。

引擎测试数据在本工作区 .cache/locator-data：沿用已核验的官方静态数据，三份 Lua 从官方1.0.5.5载体重新提取为原始字节后仅应用6处补丁。载体 SHA-256：a033aeab654f9dfddfb2ebe20b62a828ec4a8b8669943a1686f377d79202c66f。测试运行时 DLL SHA-256：c1cd5f58f670dc18807659ad8ff9e70be9e86fdd5de906ef21a82254c7365784。

隔离维护阶段因官方载体未附词典源码产生一次 nova_wx.dict.yaml 缺失日志；已核对随后实际加载 shared/build 中的预编译词典，且表文件 SHA-256 未变。这次验证的是预编译词典下的引擎输入行为，不声称从词典源码完整重建。

以上验证没有把 DLL 注册到系统，也没有启动或重启日常 Nova 服务。回调模型的边界为假的 COM/IPC 更新；引擎 DLL 为缓存构建，**不是本分支完整主程序构建或真实应用验收**。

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
4. 完整服务器/设置程序编译、实际控件可视验收、Chrome/记事本物理键盘及快捷键归属仍待验证。没有声称新安装包已可用。
5. 本轮不启动旧/新安装包 CI，不在本机注册输入法；后续编译交付必须绑定本分支实际提交和来源，不能拿旧 fork 产物替代。
