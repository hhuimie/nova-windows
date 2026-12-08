# 官方主线 + 独立字母定位补丁

## 基线与范围

- 用户所说的 main 对应此仓库的官方默认分支 **nova**。
- 起点为官方提交 [37e3628a46896d6776471246630daf16d79a55ed](https://github.com/nova-ime/nova-windows/commit/37e3628a46896d6776471246630daf16d79a55ed)。
- 独立工作区：F:/DSH/WorkSpace/nova-upstream-locator；分支 feat/letter-jump-upstream。
- 旧 fork 分支及未提交现场原样保留；不依赖、等待或下载旧 CI 产物，不把旧安装包当作本分支产物。
- **整个 WeaselTSF 目录与官方基线一致**，未移入旧 fork 的时间戳配对结构、PreserveKey 注册、Alt 消费或原生定向诊断。
- 不带候选范围过滤、候选排序、模型/词库更换、AUX 导入器修复、旧 Space 实验或插件框架改造。

## 功能

- 未上屏组词期间，默认 Ctrl + A–Z 定位输入串内部；也可选 Alt、Ctrl+Alt 或关闭。
- 任意字母模式：停在匹配字母**后**；另有音节首字母前、整个音节后两种模式，默认音节前。
- 首次从最左匹配开始，重复按同字母向右循环；使用当前全拼/双拼原码及其内部坐标映射。
- 关闭、英文、无组合等状态不触发；匹配组合中无对应字母时保持原位置。定位不上屏，Space 仍走现有整句提交。
- 设置入口为“设置 → 选项 → 字母定位”，仅新增两个下拉，不复制旧 fork 的独立页/重复入口。

**宿主限制：**这里只处理已经送达 Nova 的组合。Chrome 插件、系统、应用菜单可能先截走 Ctrl/Alt；不保证抢键优先级、左右 Alt/AltGr 的物理输入或所有应用的菜单行为。没有为此重写官方普通按键链，也没有把按键消费等同于 Windows 路由验收。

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

- 官方普通输入保护：[run_official_tsf_input_test.py](<F:/DSH/WorkSpace/nova-upstream-locator/nova/tests/run_official_tsf_input_test.py>)锁定官方 key sink 指纹，并提取四个实际普通回调。VS2019 x64/x86 编译与运行通过：接受的 Test→Real、重复 Test、Real-only、长按重复、按下/释放，以及编辑更新模拟消息时间变化；ni 为 ni，不折叠真实 nn/nnn。
- 独立定位核心：x64/x86 各 **273 checks / 0 failures**。
- 官方 Alt 转换契约：x64/x86 各 **8 checks passed**，未修改转换器；这不是左右 Alt 的真实宿主验收。
- 实际缓存 Rime DLL + 隔离用户目录：**34,641 checks / 0 failures**，五方案、各修饰键与定位模式、焦点生命周期；含 **40 组**定位后/翻页后 Space 整句提交，以及裸修饰键/按序组合的引擎状态检查。
- 全拼隔音符边界已单独见红→绿：ni'ni 的 before 循环为 0→3→0，ni' 尾部保留零编码隔音符仍可定位；普通字母/空格后缀和非法 caret 端点反例继续拒绝。真实引擎也验证三种修饰键，生产仅收窄修正两个映射谓词。
- Lua 补丁 Python **7 tests passed**，含 18 个歧义子用例、未知后续锚点失败不写入、幂等与 stale focus；生成数据连续执行结果 applied / already applied。
- 含新设置的完整头文件在 x64/x86 下 /W4 /WX /Zs 通过，不实际读写本机注册表。
- Bash 语法检查通过；未执行官方打包脚本或本机安装。原生文件保留官方 CRLF，按 cr-at-eol 空白规则检查通过。

引擎测试数据在本工作区 .cache/locator-data：沿用已核验的官方静态数据，三份 Lua 从官方1.0.5.5载体重新提取为原始字节后仅应用6处补丁。载体 SHA-256：a033aeab654f9dfddfb2ebe20b62a828ec4a8b8669943a1686f377d79202c66f。测试运行时 DLL SHA-256：c1cd5f58f670dc18807659ad8ff9e70be9e86fdd5de906ef21a82254c7365784。

隔离维护阶段因官方载体未附词典源码产生一次 nova_wx.dict.yaml 缺失日志；已核对随后实际加载 shared/build 中的预编译词典，且表文件 SHA-256 未变。这次验证的是预编译词典下的引擎输入行为，不声称从词典源码完整重建。

以上验证没有把 DLL 注册到系统，也没有启动或重启日常 Nova 服务。回调模型的边界为假的 COM/IPC 更新；引擎 DLL 为缓存构建，**不是本分支完整主程序构建或真实应用验收**。

## 重跑方式

在本分支仓库根目录的 VS Developer Prompt 中执行；x64/x86共用 build 路径时必须顺序执行。

~~~bat
python -B -I nova/tests/run_official_tsf_input_test.py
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
