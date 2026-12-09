# Nova 定位：真实宿主失败交接

更新：2026-12-09。**用户使用已交付 1.0.5.10-locator 在记事本实测：Alt 依然有问题；Ctrl+Z 在部分应用有问题。真实宿主未通过，不能以 CI 或模型通过声称已修复。**

## 本轮范围与冻结

- 本轮仅核实源码并整理交接；不实现新代码或新日志，不构建、安装、注册 IME，不 commit/push。
- 新会话优先读本文；旧说明见 [原接管交接](<F:/DSH/WorkSpace/nova-upstream-locator/HANDOFF-LOCATOR-TAKEOVER.md>)、[补丁说明](<F:/DSH/WorkSpace/nova-upstream-locator/LETTER-LOCATOR-PATCH.md>)。
- 协作偏好：除非常简单任务外全部使用子代理，主线程负责分工和验收；代理失败先消息重启几次，仍失败再换代理/路线，不直接接管复杂实现。

## 权威现场与交付身份

- 工作区：F:/DSH/WorkSpace/nova-upstream-locator；branch：feat/letter-jump-upstream。
- HEAD：2fb519472f9481600659aa7ad70668fa2413adeb（本次 git status/log 实读）。
- 官方默认分支 nova；基线 37e3628a46896d6776471246630daf16d79a55ed，是当前 HEAD 祖先。
- 开始时已存在两篇未提交修改文档：原接管交接、补丁说明；没有源码未提交修改。交付目录 1.0.5.10 与旧 1.0.5.9 均未跟踪，不能提交。
- 本次新增本文并更新上述两篇警示；未提交。旧 1.0.5.9 有已知泄漏，不作本轮证据。
- CI 48233932238：success，绑定同一 HEAD；本轮未查网络或重跑。
- 安装包：[Nova-1.0.5.10-locator-installer.exe](<F:/DSH/WorkSpace/nova-upstream-locator/output/ci-nova-1.0.5.10-locator/Nova-1.0.5.10-locator-installer.exe>)，PE 1.0.5.10，164858226 bytes。
- SHA256：7db90e9e6554617776cac832be1452443c2086faaf090d719ff4b48be1db1955。
- 既有本地结果：x64 真实 Rime 37173 checks/0 failures；core x64/x86 各335/0；设置 smoke 369 checks；安装 smoke 核验121数据文件、7原生二进制。
- 以上自动测试、安装 smoke 不等于真实 host 的物理键盘与菜单验收；本次不新增执行结果。

## 日志答案：没有新增定位专用运行日志

- 当前 TSF 路由与 helper 未发现定位 log/trace、LOG/DLOG、OutputDebugString 输出；主线程已定向检查 WeaselTSF，本文核对 [路由](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp#L229>) 和 [helper](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJumpTSF.h>)。旧工作区未集成的4个 trace 文件不属于此交付。
- 项目已有通用日志： [服务启动](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselServer/WeaselServer.cpp#L25>)加载 LogLevel；[通用开关](<F:/DSH/WorkSpace/nova-upstream-locator/include/WeaselUtility.h#L264>)读取 HKCU Software\Nova\LogLevel，缺失默认0。该值控制 DebugStream 的 OutputDebugString；不能据此断言所有 glog/DLOG 均开启。
- 已有服务端 [DLOG](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp#L312>)输出 keycode/mask/ipc_id，git blame 为2024年既有代码，非本轮定位补丁新增；Release 是否实际输出未验证。数字 keycode 仍可能揭示输入，不能当匿名诊断。
- 此 DLOG 位于服务端，不能证明 TSF Test/Real/Preserved 是否到达、授权结果、注册返回、pfEaten 或重复派发归属。
- [日志目录定义](<F:/DSH/WorkSpace/nova-upstream-locator/include/WeaselUtility.h#L38>)为进程环境展开的 %TEMP%\rime.nova；[Rime traits](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp#L135>)使用该目录。用户实际文件与展开后的绝对路径本次未检查。
- 项目已有“导出日志”；[导出实现](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselDeployer/NovaLogExport.cpp#L401>)默认桌面，并在427–440行收该目录近期 .log，做既有脱敏后写zip。已有导出不等于新增定位 TSF trace；本轮未开启、导出或收集用户日志。

## 保留契约与关键入口

- [定位核心](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJump.h>)：唯一算法、原码映射、循环及失败恢复；[服务接入](<F:/DSH/WorkSpace/nova-upstream-locator/RimeWithWeasel/RimeWithWeasel.cpp#L329>)先尝试定位再走普通 Rime。
- [TSF route/dispatch](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp#L229>)；Test/Real 四回调从400行起，Preserved 从471行起；注册生命周期在 [WeaselTSF.cpp](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/WeaselTSF.cpp>)，授权/归属策略在 [helper](<F:/DSH/WorkSpace/nova-upstream-locator/include/NovaLetterJumpTSF.h>)。
- [Alt bypass](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp#L248>)在授权匹配时令 Alt down/up 的 pfEaten=FALSE，旁路普通 Rime；命中字母才吃键。此取舍可能让应用看见系统边沿，不等于已确诊本次失败原因。
- [消费路由](<F:/DSH/WorkSpace/nova-upstream-locator/WeaselTSF/KeyEventSink.cpp#L319>)以 Test/Real 为消费入口，PreserveKey 为可失败的早期路由；已消费字母保存阶段/释放债务。模型序列不是 Windows 实际回调证据。
- Preserved 无消息号、lParam、keyup/重复标记；同GUID重复通知与真实连击信息不足，不得靠字符/时间缓存猜测合并。
- 小鹤 wwufme 候选 ww/uf/me：mode0 集合 w/u/f/m/e；mode1（默认音节前）与mode2（完整音节后）集合 w/u/m；pending尾b不入动态集合。
- scope0默认：仅命中当前模式候选可定位集合才接管；scope1全26字母：miss也吞键但不移动。Ctrl+Z是否应透传须先核 mode/scope、候选集合和组合状态。
- 同组词切 mode 应即时生效。Shift/Win/AltGr不误拦；普通 ni 与普通 Test/Real 沿官方契约，不迁移旧 fork 通用状态机。

## 新会话下一步（尚未实施）

1. 先核对实际运行版本、host 进程/DLL身份与已有日志可用性，再做最小复现；不要把旧 DLL 当已确诊。
2. 仍缺：有问题的应用名、Windows/记事本版本、Alt具体失败现象、左右modifier、按下/释放顺序、配置modifier/mode/scope。缺项留待新会话补齐，不杜撰。
3. 深度调查应先取得真实 host 的 Test/Real/Preserved 进入顺序、授权门控、pfEaten、Preserve/Unpreserve返回与 dispatch 归属/次数，再与模型对照。
4. 如后续获授权新增诊断：必须显式开关、默认关闭，只记匿名类别/状态/计数；不记录具体字母、输入文本、候选或上屏内容。用户尚未要求本轮实现日志。
5. 在证据前不猜测修改、重发修复包；不扩大到候选范围、模型或普通输入改造。保留当前交付身份与已测失败结论。

本轮到此冻结：仅文档，等待新会话继续真实宿主调查。
