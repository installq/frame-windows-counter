# Frame Window Counter 问题与修复记录

截至 2026 年 12 月 3 日，当前版本为 v1.55.0，测量结果使用 solver29。主要排查环境为 Windows、Geometry Dash 2.2081、Geode 5.11.2 和 Click Between Frames 1.5.0。

Frame window 的正确性取决于几个独立环节：录下游戏实际接受的输入、在正确的物理时机重放、恢复一致的玩家和关卡状态、使用合适的存活判定，以及满足搜索算法的假设。某一环节修好了，并不代表其他环节也已经完全准确。例如，增加二分次数可以缩小数值估计误差，却不能修复多窗口、错误的重生状态或不同起点的物理步相位。

这里的“已实现修复”表示相应代码和回归检查已经加入，不等于所有历史关卡都完成了修复后的实机复测。“已观察”表示日志或用户测试直接支持；“疑似”表示原因尚未唯一确定。版本号用于追踪修复，旧版本中后来被替代的策略会明确说明。

## 当前结论

| 问题 | 当前处理 | 状态 |
| --- | --- | --- |
| 相同整数帧输入在不同执行阶段生效 | 保存并重放原生输入 phase | 已实现修复，旧文件缺失的信息不能补造 |
| CBF 整数帧出现异常存活点 | 对帧首极小时间带使用 1/256 帧保护 | 具体异常机制已定位并处理，保留微小时间映射偏差 |
| CBF 受控时钟及 hook 顺序不一致 | 修正完整 hook 名、检查优先级、核对实际接收时间 | 已实现修复和完整性保护 |
| 切后台后 CBF 不再按子步接收输入 | 每次受控调度检查首帧状态并进行不推进物理的预热 | 已实现修复，后台切换效果仍需针对性实机复测 |
| 官方 checkpoint 漏存玩家状态 | 原生世界 checkpoint 加自定义玩家与关卡状态快照 | 已补充大量状态，不宣称任意关卡的全部状态都已覆盖 |
| dash 中途重生丢失冲刺 | 在原生加载 dash 的门槛之前恢复 Holding 与必要 buffer | 已实现修复 |
| dash 结束后旋转相位不同 | 保存 icon、glow 子节点角度及旋转 action 进度 | 已实现修复，历史 PPF 个例仍需独立复测确认 |
| accurate 的 R 被测小 | 不再用 c2 原本的 fast 窗口裁剪条件窗口 | 已实现修复并复现旧三角形 R 的产生机制 |
| SWA 遇到多个窗口 | 保留 SWA 的速度取舍，fast 支持关闭 SWA 后扫描 | 固有假设限制，不能靠更多二分消除 |
| StartPos 与从 0 开始结果不同 | 区分物理步 alignment、原生计时映射和状态差异 | 未统一，当前不承诺跨起点得到相同窗口 |
| 两次从 0 开始仍有个别差异 | 加入同前缀状态及输入完整性检查，异常时重建当前 checkpoint | 有保护措施，历史个例并未全部归因 |
| 数据看似丢失或不能热启动 | 修复 codec、profile 展示、选择优先级和删除后缓存回退 | 已实现多项修复 |
| 录制卡顿及 Run 渲染开销 | 合并异步录制保存，Run 跳过图形提交 | 已实现；仅跳过图形，不跳过物理 |

## 输入录制与重放

### 输入数量异常和输入接收对象不一致

最早的简单测试只操作一次 click 和一次 release，却显示 3 inputs。问题涉及录制的层级和原生路由：原生控制器参数不一定直接等于实际接收输入的玩家，暂停、重置和恢复也可能产生内部输入调用。直接照搬外部 macro 的事件解释，或从不合适的入口记录，容易把内部调用当作玩家操作。

v1.0.1 开始以实际接收输入的 PlayerObject 为依据记录事件和位置，单独保存原生控制器路由，并排除菜单、重置等非录制操作。真正的连续 click、连续 release 仍保留，不按“click 后必须接 release”去配对、合并或去重。

练习模式重生后，录制时间线重新走到旧事件所在帧时，旧事件会被覆盖清除；不能让上一次尝试的后半段残留并在新尝试里重复执行。起点 Holding 和初始原生 buffer 也独立保存。相关实现见 [MacroJSON.cpp](src/MacroJSON.cpp)、[Core.cpp](src/Core.cpp) 和 [Engine.cpp](src/Engine.cpp)。

### 同一帧不代表同一个输入执行时机

曾经出现“每次 Replay 都一样，但 Replay 与 Eclipse frame stepper 下手动逐帧重玩略有不同”的情况。用户当时使用 240 TPS，CBF 关闭；这说明误差不能全部归咎于 CBF 或练习重生。

具体代码缺陷是：录制观察到了原生实际接受输入的阶段，文件却只保存整数帧；Replay 又把所有事件统一放到原生 update 之前。游戏在 update 开始后、处理输入前，还会做 tick 准备和效果更新。orb 等操作可以在接收输入时立即改变状态，因此这些阶段不能互换。

v1.4.0 的 macro v3 增加 `tick-start`、`command-start`、`queue`、`command-end` 四种 phase。不开 CBF 时，重放在对应原生 hook 执行，保持同阶段事件顺序；错过阶段会报错，不能偷偷挪到下一阶段。录制还保留输入前的原生 float 坐标、double 关卡时间及 Y 速度，供第一处路径分歧定位。

已有旧 macro 没有保存的 phase 不能可靠反推。旧文件保留历史语义，新录制使用新的内容 hash。参考位置仅用于核对，不能用来强行覆盖玩家坐标或速度。[详细原生阶段证据](diagnostics/LONG-ACCURATE-2026-11-20.md)

### Holding 与仍待触发的点击 buffer 不相等

玩家可以处于按住状态，但本次 jump 或 orb buffer 已经被消耗。把“按住”直接重建成一次 `pushButton`，会凭空制造新的 buffer；只恢复输入 map，又可能遗漏 ring、robot 或左右方向等状态。

现在逻辑 Holding 与 `jumpBuffered`、ring-jump、历史 buffer、方向 Holding 等原生标志分别保存、分别恢复。在 checkpoint 或录制起点恢复状态时，优先恢复原始值，而非通过额外 click 模拟。这个修复也解释了为什么只保存 click/release 列表不足以完整描述一个从中途开始的 macro。

### CBF 录制缺少有效子步时钟

CBF 录制曾持续提示 `accepted input has no verified substep clock`。原来的时钟读取依赖某个 hook 先后顺序，可能在 `lastFrameTime` 已被 CBF 更新后才读取，又把真实的首帧或恢复边界输入误当成必须具备 midStep 的子步。

v1.9.0 增加 macro v4 的 `cbf-recorded` 和 `frame-fraction`；v1.12.0 修正时钟生命周期：在原生 scheduler 链之前锁定区间起点，在实际输入接受时读取当前区间终点、真实 step count 和原始 timestamp，再映射到整数物理帧及小数部分。真正的原生边界输入与真实子步分开处理，不能把未知 timestamp 一律写成整数帧。

CBF macro 的小数以完整精度保存，显示名称或 FW 标签的两位小数不参与宏事件序列化。CBF 文件可以用于 CBF 测量；no-CBF macro 也仍允许进入 CBF fast，便于实验，但不保证投影到另一条输入执行路径后与原生物理完全等价。[时钟换算与校验](src/CbfTiming.hpp)

### Replay 与 Run 的 CBF 选择曾经混在一起

曾发生 no-CBF macro 的 Replay 因当前设置选了 CBF fast 而开启 CBF，导致完整回放死亡。另一个容易混淆的现象是：先用原生 Replay，再手动打开 CBF，看起来能过；这不等于 bot 已切换为 timestamp 子步注入路径。

当前规则是：Record 和 Run 按所选测量模式配置 CBF；Replay 按 macro 本身的录制类型配置。no-CBF macro 的 Replay 自动关闭 CBF，CBF macro 的 Replay 自动开启 CBF。测量结果的模式、标签和统计不改变这项路由选择。v1.18.1 专门修复了 Replay 的类型选择。[实现记录](CHANGELOG.md)

## CBF 时间边界与调度

### 整数帧异常存活导致 Trip B 窗口变大

Trip 的典型错误是同一处平地跳刺：Trip B 的 no-CBF macro 在 CBF fast 下测出 `11.30859375f`，Trip A 的 CBF macro 测出约 `8.41796875f`。用户实测确认后者正确。

旧日志中，Trip B 的 `x=-5` 存活，而紧邻的 `x=-5.01953125` 已死亡。多个前面的跳跃也出现仅整数时刻异常存活的形状。这会让二分把一个孤立异常点当成连续窗口内点，卡住错误的早侧边界。两组绝对晚边界接近；这次差异并非 release 后移范围不足造成。

具体触发链是帧首 timestamp 与 CBF 的 `lastFrameTime` 重合，产生极小子步；游戏在真正投递输入之前已经执行一次退化玩家更新。结合本地 GD 的速度舍入，过小的时间扰动仍可能无法正常更新地面状态。CBF 的相关队列和子步实现可核对 [v1.5.0 源码](https://github.com/theyareonit/Click-Between-Frames/blob/v1.5.0/src/main.cpp)。

v1.26.0 采用保护映射：一个 240 Hz tick 内，小数部分小于 `1/256` 的事件统一放到 `1/256`；其余可表示的小数保持原值。`1/256f = 0.00390625f`，约 16.28 微秒。Run、CBF Replay 以及端点 marker 使用同一映射，并从真实量化后的 QPC 区间生成 timestamp，不直接拼接理想墙钟数。

这处理的是已定位的帧首退化问题，不是把所有事件整体晚移一帧。原 macro 不修改；每次按绝对事件时间映射，也不会把每个输入的小偏移累加到后续时间。保护带内仍存在至多约 `0.00390625f` 的注入时间变化，不同的极近时间也可能映射到同一 timestamp，不能称为数学上完全无扰动。对合法至少相隔一帧的测量事件，映射保持顺序和间距约束；极近的源事件仍需按其实际输入次序解释。[保护映射](src/CbfTiming.hpp)、[历史异常模型测试](tests/core.cpp)、[Trip 排查记录](diagnostics/LONG-ACCURATE-2026-11-20.md)

### hook 优先级没有真正设置成功

为让 FWC 先建立受控时钟、再交给 CBF 使用，代码需要正确设置 scheduler hook 顺序。旧代码查找 `CCScheduler::update`，但 Geode 生成的完整键是 `cocos2d::CCScheduler::update`；查找失败的返回值被忽略了。

v1.28.0 修正完整名称，并检查设置结果、记录实际优先级。FWC 为每个模拟 tick 建立受控 QPC 区间；输入接受时再核对实际 timestamp 和执行帧，不能只相信“本来打算放在这个时刻”。这关闭了一个已确认的调度配置漏洞，但不能据此断言所有历史轨迹差异都由这个名称错误造成。

### 放置 checkpoint 边界时出现时钟差一 tick

另一次 `CBF frame clock does not match the controlled scheduler interval` 有不同原因：Advance 已到放置 checkpoint 的控制边界，scheduler 时钟和 Cocos actions 却先前进了，`beforeTick` 随后拒绝推进实际游戏物理。CBF 保存的上一帧时间与物理状态于是错开。

v1.31.0 将 Advance 到 AtAnchor 的控制转移放到 `prepareClock` 之前。控制边界不能伪装成一个完整物理 tick，也不能只补时间、漏掉物理。这里保留时钟校验，修正执行顺序；没有通过放宽报错阈值隐藏不一致。[scheduler 与恢复逻辑](src/main.cpp)、[Engine.cpp](src/Engine.cpp)

### 切到后台后落入普通输入路径

用户确认曾把测量中的游戏从前台切到后台，没有主动暂停。三份 v1.31 日志共记录 8 次相同形状的失败：FWC 排队的 timestamp 在正确区间内，按钮身份也匹配，但接收时变成 `native-mid-step=false`、原生 timestamp 为 0。

CBF 在失去焦点时会重新设置首帧状态；旧 FWC 只在开始或重置时预热，漏掉了运行中再次出现的恢复首帧。于是部分事件没有按预期子步交付，而由普通队列接受。这个分支与用户没有点暂停并不矛盾。[CBF 首帧与失焦分支](https://github.com/theyareonit/Click-Between-Frames/blob/v1.5.0/src/main.cpp)

v1.32.0 在每次受控调度时检查已验证的只读原生状态，需要时先做控制预热。预热不推进关卡帧、不发送 macro 输入、不消耗 Replay 或慢速 debug 的物理额度；暂时暂停所有正在运行的 Cocos action target，随后只恢复刚才暂停的集合，避免玩家动画或移动物体单独前进。

接口以当前受支持 CBF DLL 的 hash 和指令签名校验。未知二进制布局不能照着旧偏移访问。严格的实际输入身份与 timestamp 核对继续保留，不把普通路径的零 timestamp 当成合法子步。代码、保存日志形状和核心回归已覆盖该缺陷；这项后台切换修复仍需针对性实机确认。[证据](diagnostics/cbf-focus-failure-evidence.json)、[接口审计](diagnostics/audit-cbf-bridge.py)、[CbfEngine.cpp](src/CbfEngine.cpp)

### 同一重生点和输入时间下前缀仍然不同

Trip A 的另一处历史差异是 `8.515625f` 与 `7.734375f`。在同一重生点、相同 `+4.0625f` 输入时刻下，两次试验在 click 接受前的 X 已相差 `0.939453125`。该差值接近本应发生的小数子步水平位移；这是试验执行不一致的证据，不能用两个不同 macro 本来的 X 不同解释。

原 release 距 click 约 `27.74477f`，在 F20 域以外，不需要短按 carry。另一次异常存活甚至没有移动 release，因此不能把这个个例直接归因于 release 被延后。调度顺序、实际子步执行和恢复状态都需要检查，旧日志没有唯一定位最低层原因。

v1.29.0 增加被动试验完整性检查：只比较相同 macro、相同 snapshot、相同观察时刻和已经执行的相同输入前缀；不同宏或刻意偏移后的不同前缀不混比。同时核对实际接收输入的身份、时间区间、物理帧和小数。无效试验不进入 Alive/Dead 统计；先丢弃未完成窗口并从 origin 重建一次，仍不一致则停下，保留已完成数据。

这与旧的“CBF checkpoint 前后整条 +0 路径逐 tick 求相等”不同。当前同前缀位置比较容忍至少 0.02 世界单位，并随原生 float 间距放宽；Y 速度和旋转另有对应容差。输入 timestamp 与时钟区间错配仍是结构错误，不能通过挪动参考 input 来掩盖。

这是一套错误检测与隔离措施，不等于该历史 `0.78125f` 差异已被某一字段修复并实机证明。核对过公开 bot 的实现也不能替代对当前关卡与完整 CBF 状态的验证。[Trip 因果证据](diagnostics/trip-causality-evidence.json)、[TrialIntegrity.hpp](src/TrialIntegrity.hpp)、[IntegrityEngine.cpp](src/IntegrityEngine.cpp)

2026 年 11 月 28 日，v1.36 的 `ppf full new` 也在末尾 #647 停在同前缀旋转检查。该文件是从 0 开始的 no-CBF macro；原始 +0 两次都存活到录制结束 f30456。失败出现在 -15f 的 click-only 与联动 release 测试之间，早于二分：恢复后角度均为约 189.49 度，但 click-only 输入前变成约 155.29 度；另一试验在同帧比较时被拒绝。X 相同，Y 仅差约 0.00049，时钟区间匹配。这能定位到恢复后到输入前的状态不一致，不能唯一证明某个遗漏字段或将旋转当作纯视觉忽略。

v1.37 对反复发生的完整性错误启用局部后备：重建一次 checkpoint 仍不一致时，只对该 input 的每次试验从 origin 重放前缀，避免继续恢复这个可疑 checkpoint。保留候选时刻和联动规则、严格时间戳与状态检查；origin 路径仍不一致则停止。不同次重建的 origin checkpoint 共享稳定的检查范围，不能每次清掉证据来隐藏重复分歧。保持已有 solver24 和前面 624 个完成项可热启动，未回退一位小数或 12 次二分。[此次事件时间线](diagnostics/ppf-last-prefix-timeline.log)、[原始提取](diagnostics/ppf-last-prefix-events.json)、[RecoveryEngine.cpp](src/RecoveryEngine.cpp)

## Checkpoint 状态与崩溃

### 官方 checkpoint 不能独立保证精确重放

出现过从头 Replay 能过，但从测量 checkpoint 重生后出现 `recorded path differs` 或 `(0,0)` 死亡的情况。仅恢复位置、速度、Holding 不足以还原所有会参与后续物理计算的状态。旋转、斜坡接触、内部逻辑位置、力、boost、上次起跳与落地时间、orb buffer 等都可能影响继续运行。

当前使用原生世界 checkpoint，再叠加自定义玩家与关卡状态，而非只靠官方 PlayerCheckpoint。玩家值字段由早期 209 项扩展到 249 项，并包含独立的 Cocos position、X/Y rotation、signed scale 和 skew。变换 setter 可能修改其他缓存，所以先正确恢复变换并失效碰撞缓存，再恢复独立逻辑字段。玩家状态和世界状态在同一稳定物理边界采集；不能给较早的世界快照配上较晚的玩家状态。

补充状态还包括 GJGameState、随机种子、variance 表、物理余量，以及普通和 persistent item/timer 数据。已知集合按需要复制内容或保留对象身份，不共享会继续变化的 primitive value 对象。正常关卡对象的生命周期和场景所有权仍交给原生系统。

调研曾参考 zBot、ToastyReplay 和保存的 Silicate 风格实现。已留存的 GucciBot 检查点实现明确说明与 Silicate 的关系；FWC 的字段和容器恢复按当前 GD 绑定独立实现，没有把其他 bot 的引擎链接进来。当前 Silicate 源码不可获取的情况，不能用宣传或更新说明替代实现核查。[原生字段表](src/PlayerStateFields.hpp)、[关卡快照](src/TrialLayer.hpp)、[调研与覆盖记录](diagnostics/LONG-ACCURATE-2026-11-20.md)

### dash 重生时恢复 Holding 太晚

第一个 dash 个例发生在 dash orb 的 release 前。自动重生后冲刺消失，随后的 Y 和 Y 速度偏离。原生加载流程会先用真实 UI 按键覆盖 checkpoint 的 jump 位，再决定是否恢复 dash。FWC 原来等 `resetLevel` 返回后才恢复 Holding，已经错过该判断，还可能污染下一次复用的 checkpoint。

v1.5.1 在重置前、层 checkpoint 加载前和玩家加载门槛前准备必要输入状态；对活跃且按住的 dash，保证原生加载 dash 的条件成立。之后恢复 dash 方向、角度、起始时间、ring 和 fire frame。用保留引用的 guard 保护原 checkpoint 的 jump 位，防止一次测试改变后续测试的起点。

这不需要额外注入一次玩家 click，也不改正常手动练习模式的按键行为。[dash 加载证据](diagnostics/LONG-ACCURATE-2026-11-20.md)、[CheckpointInput.hpp](src/CheckpointInput.hpp)、[CbfCheckpointGate.hpp](src/CbfCheckpointGate.hpp)

### dash 子节点旋转 action 漏存

后来的 PPF 同起点比较还有一个更隐蔽的状态差异：#368 的普通测量为 `12.24609375f`，fresh 为 `12.8759765625f`。位置和速度相同，旋转角却相差约 440 度，也就是模 360 后约 80 度。分歧从粉 dash 中途的 checkpoint 之后出现，并经过后面的绿 orb 保留下来；不能因为后来出现绿 orb，就直接说绿 orb 是根因。

本地原生实现表明 dash 在 icon 和 glow 子节点上运行带 tag 12 的 `CCRepeatForever` / `CCRotateBy`。结束 dash 时，游戏会读取 icon 的角度写回玩家。只保存 PlayerObject 根节点角度，会漏掉这个未来才反馈到物理状态的相位。

v1.31.0 增加两个子节点的准确角度，以及 action 的 duration、elapsed、firstTick、speed、tag、起始角度和旋转量。每次恢复创建独立 action，先按原生方式启动，再恢复进度与精确角度；不共用可变 action，也不靠额外 step 来“追帧”。预热时也不能单独推进这些 action。

修复已覆盖测量和录制自定义 checkpoint；历史 `0.6298828125f` 差异是否因此完全消失，仍需针对同一段实机复测。[DashRotation.hpp](src/DashRotation.hpp)、[DashSprites.cpp](src/DashSprites.cpp)、[dash 分歧证据](diagnostics/ppf-dash-prefix-evidence.json)

### R 的中心前后变成不同结果

accurate 曾在初始 `(0,0)` 存活后，于实际扫描或扫描结束时又在 `(0,0)` 死亡，例如 pair #22。没有任何偏移也能改变结局时，当前 pair 的 R 不能继续当作可信数据。

修复包括还原容易跨重试积累的 persistent item/timer 状态，对同一原始路径重复核对，并在不一致时丢弃未完成 pair，保存原因和已完成 pair。不开 CBF 时保留更严格的路径核对；CBF 下移除了旧的重生前后微小逐帧误差即终止策略，使用受控恢复、明显偏差检测和同前缀完整性检查。

当前恢复先从该 macro 的真实 origin 重放到 c1 的合法左边界，重新放置 checkpoint。CBF 不会常规对每个候选都完整重跑；开启 fresh 选项时，先完成 SWA 的初始端点筛选，只对未被跳过的 input 做一次主动重建。v1.24 曾做的强制 origin 边界审计过重，v1.25 已撤回，不能当成当前流程。[恢复实现](src/RecoveryEngine.cpp)、[完整性实现](src/IntegrityEngine.cpp)

### 不能把所有相关崩溃都归结为快照占用内存

几次崩溃已经定位到不同的生命周期或类型问题：

| 现象 | 定位到的缺陷 | 处理 |
| --- | --- | --- |
| 修改关卡后重进崩溃 | detach 期间对旧场景节点执行 `refreshMarkers` | 先撤销场景访问，再清理；节点用 WeakRef，更新核对 session |
| fast 完成后进入 accurate 崩溃 | `CCArray::createWithArray` 深拷贝不支持 copy 的 CheckpointObject，得到 null 后 retain | 只保留原对象引用与顺序，禁止深拷贝 checkpoint |
| 删除练习点后普通复活崩溃 | FWC 把测量点写进原生 StartPos 使用的 `m_currentCheckpoint`，删除后成为悬空指针 | 不再写该字段；通过 practice 栈和受控加载选择测量点 |
| 测量一开始所有模式崩溃 | `m_unk958` 被绑定标注为 `CCArray*`，实机位模式并非有效对象，调用 count 崩溃 | 以不透明值保存完整字节，不解引用、不 retain/release |
| 测若干次后 sprite batch 排序崩溃 | 图形 bookkeeping 异常；发现 checkpoint 放置漏 activate 和原始 activation 位直接回写 | 补齐原生 create/store/activate，移除绕过场景管理的整关 flag 回写 |

最后一项的崩溃栈证明图形状态异常，但没有唯一证明是哪一次写入最早破坏了 atlas；不能把修复范围描述成已还原全部因果链。`m_unk958` 的无效位模式则有确切堆栈和调用位置，是新增字段覆盖时引入的实际回归。

因此，“保存更多字段”必须与“按真实类型和所有权恢复”同时成立。不能 raw copy 整个 PlayerObject、vtable、引用计数、场景 manager 或 atlas 内部所有权。当前保留完整的已选玩家值字段；原生负责的对象结构不通过盲拷贝还原。[场景崩溃](diagnostics/CRASH-2026-11-15.md)、[accurate 深拷贝崩溃](diagnostics/ACCURATE-CRASH-2026-11-19.md)、[字段与图形崩溃记录](diagnostics/LONG-ACCURATE-2026-11-20.md)

### 录制也需要自定义 checkpoint 和数量限制

如果录制时本身从不完整的官方 checkpoint 复活，文件参考路径就可能已经与从头路径不同。因此 Record 中加入默认 V 键，排队到下一稳定 tick 放置原生 checkpoint，并配套采集自定义玩家状态；Record 下普通 checkpoint 请求也走稳定边界流程。

Record 和 Run 的 practice 点及快照最多保留 5 个，保护当前 anchor 和必要 origin。移除通过原生 `removeCheckpoint(true)` 完成，连同 marker、粒子和 section 引用一起清理；不能只删数组或任意释放节点。这是生命周期与空间控制，不是对历史崩溃“内存不够”的确认。

## 存活判定与测量边界

### 明明只有 4f 却被标成大于 F

早期简单 click/release 测试被判为 `>F-skipped`。旧重试可能继承前一次通关状态，或只看玩家最终 dead 标志，而错过已发生的致命碰撞和本次 input 是否真正执行。

v1.0.2 改为每次 attempt 独立的碰撞、死亡、完成与目标已发送证据。重试清空旧证据；同一 tick 死亡优先于完成；只到达 100% 或保留 `hasCompletedLevel` 不算本次通过。在判定时必须确认目标事件已经执行。该规则也避免其他模组延迟或屏蔽 dead 状态时把已撞死的试验判活。

### wave release 被距离阈值误判

为了排除“没有死，但已经走上明显错误路径”的候选，所有模式在判定时刻比较实际玩家中心与正常 macro 同一时刻的位置；dual 时分别检查活跃玩家。超过设置的距离也算失败，中间路径允许不同。

最初默认 30 世界单位。用户实测 wave release 的正常偏移轨迹会超过这个阈值，调到 120 后结果正常，因此 v1.14.1 将默认值改为 120。release 会立即改变 wave 的后续下降方向，合法轨迹在判定点也可能与原路径相距较远；click 另有 corresponding-release 的替代试验，可能使问题表现不同。这不是 release 使用了另一条距离公式，亦不代表 click 永远不会受该阈值影响。

距离判定本身是可调的有效路径限制，并非游戏原生“死亡”的同义词。不同阈值得到的结果可能不同，阈值属于结果配置；不能把距离拒绝直接记录为碰撞。[ReferencePath.hpp](src/ReferencePath.hpp)、[PathEngine.cpp](src/PathEngine.cpp)

### 判定时刻过晚导致波形偏移被测小

旧规则在目标输入提前后仍要求活到未偏移的后续判定时刻，可能把本来可与下一 input 一起提前的动作判死。

v1.11.0 改为 fast 与 CBF fast 的真实后继判定时刻取 `min(t, t+x)`。click 的 t 是 corresponding release 之后的下一 click 时刻；release 的 t 是下一 click 时刻。accurate 和 optimize 的 pair 则取 `min(t_c3, t_c3+y)`，其中 y 是 c2 的偏移。虚拟尾部不套用不存在后继的提前规则。

CBF 的小数端点必须按实际时间采集状态，不能向下取整一帧；正常参考路径也必须取这个精确判定时刻。到达判定后该 tick 剩余部分才发生的碰撞不能倒灌成本次更早端点的失败。该改动与距离阈值修复是两件事。[端点与 horizon 实现](src/Core.cpp)、[CbfEngine.cpp](src/CbfEngine.cpp)

### 相邻 input 中点限制过紧和短按 release 阻挡 click

最初把相邻 input 的空隙按中点分配，实际测试表明它会额外缩小可测范围。v1.14.0 改为先取 `[-F,+F]`，再按前后 input 各至少相隔 1 个 240 Hz 帧裁剪，起止还受录制区间限制。

v1.21.0 又加入 click 特例：晚侧可以超过紧邻 input 的原时刻，最多到 `+F`，同时不超过下下个 input 的两帧前。当紧邻 input 与移后的 click 不足一帧时，将它推到 click 后一帧。只联动这个紧邻事件，不递归推动整条宏；它通常是 release，但规则按紧邻 input 生效。

所有模式共用边界、合法性与 schedule，CBF 保留小数。pair 中正在独立测量的 c2 仍使用指定 y，冲突组合判为无效，不能把多个 y 都推到同一时刻重复计数。最后一个事件还受录制末端约束，不能把输入发到文件定义的结束之外。

这个特例解决短按 click 不能越过原 release 的结构限制，但旧 Trip `11.31 / 8.42` 的日志后来定位在早边界，不能继续把那次错误解释为 release clipping。[公共边界和事件调度](src/Core.cpp)

## accurate 与 optimize

### accurate 的条件窗口被原 fast 窗口裁小

用户给出的 R 为：

```text
[0,0,0,0,0,0,0,1,2,3,4,3,2,0,0,0,0,0,0,0,0]
```

按公式算出 `(3,3)` 本身没有错；错因在于旧搜索用 c2 在原始前缀下的 fast 生存 mask 限制了 c1 偏移后的条件 y。c1 改了以后，c2 的有效窗口可以平移，未必还落在原来的 mask 内。一个始终宽 4 的移动窗口被固定范围裁切，正好能产生 `1,2,3,4,3,2` 形状。

v1.3.0 保留 >F 过滤和 c1 的 fast x 剪枝，但不再用 c2 原 fast mask 裁掉条件搜索。对固定 x，先试 `y=0,+1,-1,+2,-2,...` 找到第一处存活，再从该 anchor 向两边扩展，到死亡、合法边界或距离 anchor 的 F 为止；已经测过的 y 不重复计算。c1 与 c2 之间被过滤掉的事件仍按 macro 执行，只是不能作为保留 pair 的成员。

R 仍保存完整 `2F+1` 个位置；被裁掉或失败的 x 记 0。`calc` 不考虑任何包含 R=0 的候选区间，多个 pair 对同一 input 的贡献取最小。保存 `row-tests`、anchor、端点与实际 probe，便于以后区分“calc 错”与“R 错”。当前 accurate 只支持 SWA，不应把条件搜索得到的单段宽度当成任意多窗口的总宽度。[AccuratePlan 与 calc](src/Core.cpp)、[PairJSON.cpp](src/PairJSON.cpp)

### optimize 中点活到 c3 仍可能在后面死亡

有一次 optimize #6 选择中点 `+2f` 后死亡，不能仅据此认定 R 中间出现了 0。日志恢复的实际数组为：

```text
R = [0,0,0,0,0,0,0,0,0,4,5,4,4,7,5,5,0,0,0,0,0]
最优区间 [-1,+5]，f1=7，f2=4，中点 +2
```

选区每一项都大于 0。该候选通过 pair 的 f27302，却在 f27312 碰撞，已经在判定终点之后。它说明局部两 input 模型不能保证任意远的未来；既不能单凭这次死亡宣布 calc 错，也不能证明一定是快照漏字段。

当前 optimize 按用户要求使用局部 pair，不再对每次提交强制跑完整关通关验证。修改前仍核对当前局部候选，已通过的修改和进度一起原子提交。最终宏的完整可通关性仍需要 Replay 验证，局部优化没有全局成功保证。[恢复出的 grid](diagnostics/optimize-6-recovered.json)、[OptimizeEngine.cpp](src/OptimizeEngine.cpp)

### optimize 继续测无论如何都无法被 c2 挽救的 x

旧搜索中，c1 的某些候选在 c2 最早可能生效之前就已死，却继续枚举 c2 的全部 y，浪费大量时间。

现在先将每个合法 x 测到 c2 最早合法时刻之前。这个因果前缀已经死亡则直接 `R_x=0`，跳过所有 y；这一预检不套用最终端点距离限制，因为暂时偏离以后仍可能被修复。仅仅 `y=0` 失败不能把整行判 0，其他 y 可能救活它。

连续 >F 输入也不再全部尝试优化：只有其后第一个或第二个原始 input 是 ≤F 时才调整该 >F 输入；更远的前段直接跳过。≤F 输入继续按原来的局部 pair 方法处理。[选择与前缀预检](src/Core.cpp)、[OptimizeEngine.cpp](src/OptimizeEngine.cpp)

### optimize 使用了旧前缀或旧 checkpoint

optimize 会真实修改 macro。若测后面的输入时仍执行修改前的前缀，或者复用旧前缀生成的 checkpoint，后续 R 就没有对应到正在优化的宏。

当前每次提交同时保存实际事件时间与进度，后续重放使用已提交的 macro；checkpoint 具有 level、初始状态和已执行输入前缀的来源信息。修改时刻、phase 或路由不匹配的旧 checkpoint 不能复用。必要时从 origin 按当前已提交前缀重建，不能拿未来过滤点当成较早位置的起点。

早期关尾卡死还涉及原生通关由物理 tick 外的延迟 Cocos action 完成，不能只在物理 tick 里等 callback。v1.7.0 补了延迟完成门槛，后续 v1.13.0 则按用户要求移除每步整关通关验证，减少无意义长尾等待。后来的策略已取代早期“每次改完必须通关”的描述。

### optimize 的原始加零失败不应直接终止

前面的 input 已修改，当前 input 的旧时刻不再存活，在 optimize 中属于可能的正常现象。

当前先用原版 fast 的规则搜索 `0,-1,+1,-2,+2,...`，最多到 `-2F,+2F`，同时遵守邻居和录制边界。找到存活候选后，必要时连同对应 release 的偏移一起提交为新基准，记录 rebase 历史，再从 origin 重放到新基准的 checkpoint 左边界。失败候选不能提前写回 macro，搜索也不能无限越过相邻输入。

CBF fast 的恢复参考搜索使用另一顺序 `+1,-1,+2,-2,...`。记录采用 `-1f` 只表示它是搜索中第一个通过的整数候选，不能解释成“录制时钟恰好错了一帧”。普通测量的参考修正也不修改源 macro。[恢复实现](src/RecoveryEngine.cpp)、[OptimizeEngine.cpp](src/OptimizeEngine.cpp)

## 搜索假设与尚未统一的情况

### 多窗口会破坏 SWA 的端点跳过和二分

SWA 假设同一个 input 的存活集合只有中间一段连续窗口。这个前提成立时，端点筛选和二分很快；前提不成立时，`-F` 或 `+F` 活不代表包含 `0` 的窗口一定很宽，二分的采样也可能落进其他岛状存活区间。

最近 PPF F14、fresh F14 与 F20 的比较中，F14 两组的 91 个 click 和 22 个 release 数值完全一致；与 F20 对比出现以下五处较突出差异：

| Input | 类型和帧 | F14 与 fresh F14 | F20 | 观察 |
| --- | --- | ---:| ---:| --- |
| #145 | click f6327 | 13.78125 | 13.6328125 | 差 0.1484375f |
| #438 | release f19423 | 13.302734375 | 12.98828125 | 差 0.314453125f |
| #128 | release f5639 | 8.107421875 | 8.046875 | 差 0.060546875f |
| #223 | click f8757 | 13.75390625 | 跳过 | F20 的 -20f 联动 release 试验存活 |
| #398 | click f17872 | 12.00390625 | 跳过 | F20 的 -20f 只移 click 试验存活 |

用户后续测试认为这五处很可能存在多个窗口。特别是 `-20` 活、`-14` 死、`0` 活，在试验状态一致的前提下已违反单窗口假设。因此目前标为疑似多窗口，不把它们直接当成新一轮快照或浮点 bug；也没有把五处全部实证归因到同一机制。

fast 关闭 SWA 后会逐个整数偏移扫描；CBF multi 以穷举整数种子定位各段，再细化边界。它们能检查被整数采样捕捉到的多段窗口，但完全夹在相邻整数点之间的狭窄独立窗口仍可能漏检。accurate 和 optimize 当前的条件扩展依然采用单段搜索，不支持完整多窗口最优求解。[完整比较](diagnostics/ppf-f14-f20-comparison.csv)、[原始摘要](diagnostics/ppf-f14-f20-comparison.json)、[相关 trial](diagnostics/ppf-f14-f20-outlier-traces.json)

### 二分精度与显示位数的取舍

CBF 标签显示两位小数，旧算法却只做每侧 10 次二分。初始单侧括区为 F 时，最终括区宽度是 `F/1024`：F20 时约 `0.01953125f`。这会产生可见的百分位估计误差，甚至真宽度 9.999 的合成例子估计为恰好 10。

v1.34.0 改为每侧 16 次，SWA 和 multi 细化、可选 release-search 对比均生效。F20 时最终单侧括区宽度约 `0.00030518f`，F14 时约 `0.00021362f`；保存边界取最终括区中点。新 profile 使用 solver23，并要求 `cbf-bisection-steps:16`，不把旧十次结果混入热启动。

这些是针对一致、单窗口生死判定的数值误差界限。它不消除帧首保护映射、游戏原生计算误差、快照差异、多窗口或 alignment，也不表示底层只保存可见的小数位。

v1.36.0 按用户要求改为每侧 12 次二分、自动标签四舍五入保留一位，以降低运行开销。F20 的最终单侧括区宽度为约 `0.00488281f`，`10.9879302978515625` 显示 `11.0`，`2.9880523681640625` 显示 `3.0`。新结果是 solver24，旧 solver23 仍保留 16 次的元数据和原始值，可加载展示，但不与新版混合热启动。手工数字和文字不自动重写；颜色、声音和计数仍直接从原始宽度取整。[二分常量](src/Core.hpp)、[ContinuousPlan](src/Core.cpp)、[multi 细化](src/Engine.cpp)

### 宏后半段的同帧短按导致开头就报 reference 越界

`ppf full new` 在 v1.34.0 的两次 Run 都于 f0 停止，原因均为 `CBF reference outside the input's legal interval`。源宏从 0 开始，共 648 个事件；实际触发点是 #347 click 和 #348 release 都录在 f14158。#348 的测量参考至少要在前一 input 后一帧，因此源偏移合法域为 [1,96]，原始 +0 不在其中。

错误来自预处理对整份 macro 立即调用严格参考点校验，把还未测量、没有参考修正的零值，当成已经确认的合法 reference。后半段一个短按于是阻止了前半段所有测量。录制同帧 click/release 本身合法，起点也确实是 0；现有两份失败日志不支持“死亡时开启 Record 把旧时间混进文件”的解释。同一份文件与该配置的这两次失败是确定性的，录制时短按是否被分到同一帧会使不同录制的表现不同。

v1.35.0 区分未解决的零参考与已采用参考。预处理保留真实区间并继续；测到 #348 时先按既有顺序选择合法 +1 候选，用该候选建立时间表和 checkpoint，存活才采用，失败继续有界搜索。无合法候选时报告具体 input 并保留此前结果。没有删事件、移动源宏、放宽一帧间隔或忽略无效非零参考。原生 Replay 仍按源文件执行。[只读实际宏规划](diagnostics/ppf-full-new-reference-plan.log)、[CbfEngine.cpp](src/CbfEngine.cpp)

### Frame alignment 使不同起点不一定具有相同窗口

这里的 alignment 指物理基础 tick 的相位：相对于关卡空间位置，各个离散物理步和碰撞过程发生在哪些具体时刻。即使基础频率同为 240 Hz，从 0 出发与从 StartPos 出发也未必具有相同相位和历史状态。CBF 提高输入时间分辨率，不会让整个游戏变成没有基础 tick、没有分步顺序的连续物理；CBF 路径还可能在输入子步做额外碰撞处理，不能把它简化成所有检测都只在一个固定网格上发生。

因此，同一平地跳刺、ball timing，在不同起点测得的窗口可能不同；仅给事件统一加一个时间偏移，或提高二分次数，不足以保证两次模拟完全等价。用户已通过测试将它识别为不同起点比较的重要机制限制。本项目当前没有实现把任意 StartPos 的完整物理相位和历史状态强行还原到从 0 出发的通用方案，也不以修改原生物理来制造相同答案。

当前采取的范围控制是：需要核对重复性时，使用同一 macro、同一 origin、同一关卡修订与物理配置；从 0 重建参考前缀得到的 checkpoint，与直接从空间相近的 StartPos 开始不是同一种实验。跨起点差异不能自动判断为 bug；同起点同前缀的差异也不能反过来用 alignment 一概解释。

“整个社区都没有办法解决”不是本项目能够证明的全球性结论。这里保留的工程结论是：当前没有通用跨起点等价保证，alignment 限制尚未消除。

### StartPos 原生计时与完整宏的绝对帧并非总能直接对齐

这项问题需要与 alignment 分开。PPF 76% 的源事件在一段经过验证的匀速直线中，原生 raw timer 相对完整宏对应物理位置的时钟约提前 `7.6413f`；该中途宏还具有约 `0.3428f` 的小数时钟相位。当前 `Engine::frame()` 使用原生 `levelTime*240` 取整，并没有从完整宏前缀建立一个普遍适用的 StartPos 绝对帧映射。

它说明不能把 StartPos 给出的时间直接视为完整宏相同位置的绝对帧。这个约 7.64f 只来自已检查的 PPF 源数据区间，不能推广到其他 StartPos，更不能用 X 位置在传送门、reverse 或 timewarp 后套一个全局换算。

当前没有针对它加入猜测性的全局补偿。依赖完整宏绝对时序时，可靠的基准来源仍是同 origin 的实际前缀重放。该计时映射与碰撞相位是不同因素；不能说用户识别 alignment 后就已经把计时映射也修好了。[离线映射脚本](diagnostics/analyze-startpos-timeline.py)、[映射结果](diagnostics/ppf-startpos-timeline.json)

### 掉帧与长关 offsync 不能只凭结果差异判定

完整 PPF 与末段宏最后一跳曾相差约 `0.60547f`，ball timing 曾得到约 6f 和 7f。这些结果差异本身不能证明掉帧。完整宏所检查的 19009 个输入接受回调均对应正确物理 tick 与子帧映射；这不等于证明全部状态确定性，但没有提供“漏了一物理帧”的证据。

完整源宏约 29997 帧后的 `levelTime*240` 偏差为 `0.00156446546f`，能由 float32 的 `1/240` 步长舍入完全解释。这个量级远小于 0.5 或 1 帧，不能混为同一类 offsync。

FWC 受控 Run/Replay 按模拟 tick 推进时钟，单纯渲染慢应主要影响完成所需墙钟时间；一旦外部 hook 改变实际物理 stepping、首帧路径或状态，仍可能发生不同结果。CBF 的官方使用说明要求关闭外部 TPS Bypass/Draw Divide；它自带的 Physics Bypass 会改变步进方式，不能与外部 240 TPS bypass 或 FWC 的受控调度混称。[CBF 使用说明](https://github.com/theyareonit/Click-Between-Frames/blob/v1.5.0/README.md)、[PPF 计时核查](diagnostics/LONG-ACCURATE-2026-11-20.md)

## 保存与热启动

### accurate 的 R 看似没有保存

这里发生过两类不同问题。第一类崩溃发生在 fast filter 刚完成、尚未执行任何 accurate pair 时，文件里没有 R 是因为还没有测出 R；屏幕上看到的是 fast 预处理结果。修复点是深拷贝 checkpoint 的崩溃，以及在切换阶段、回到起点之前保存 fast 配置、planned pairs 和 phase。

第二类确实已经保存了 R，却在重载时报 `malformed results: invalid or missing field: index`。matjson 的默认 `Value()` 是空 object `{}`，旧代码把“没有 c2/c3”的虚拟后继写成 `{}`，解码器却只把 null 当作缺失，于是尝试从空对象读取 index。

v1.2.0 写显式 JSON null，兼容历史空 object 哨兵，真实非空的畸形对象仍拒绝。独立 pair codec 对终止 pair、真实 index 0、JSON dump/parse 和摘要 minima 做回归。数据曾经写进文件，不应把加载失败一概描述成硬盘数据丢失。[加载修复记录](diagnostics/ACCURATE-RELOAD-STATS.md)、[PairJSON.cpp](src/PairJSON.cpp)

### 选中宏后 Profiles 为空

排查过“关游戏重开就没数据”的报告，实际匹配当前宏的七份文件都能通过共享 decoder；当时未发现不同 macro 互相覆盖。旧 UI 会按当前 level、solver 或有效性默默过滤，运行时关卡指纹变化也可能把已有文件藏起来。

当前按 macro 内容 hash 绑定结果，附完整测量关卡 SHA-256、模式、F、SWA、solver、距离及其他选项。列表展示历史配置和异修订信息，加载失败给出原因；当前场景的关卡指纹固定，不能每次从会变化的运行时数据重新求 hash。重命名不改变物理 hash；复制相同物理内容也不凭显示名称隔离结果。

因此，多份同关 macro 不应按“同一个关卡一个结果文件”处理；相同内容的副本可能共享可复用结果，内容或配置改变则是不同身份。较新的文件名还缩短了关卡 hash 部分以控制 Windows 路径长度，文件内部仍校验完整 hash。[Storage.cpp](src/Storage.cpp)、[ProfileJSON.cpp](src/ProfileJSON.cpp)

### Load 后仍从头测和删除后旧数据复活

旧 Run 会无条件自动查找 profile，覆盖用户刚 Load 的内存结果。删除几个 fw 后，另一个较旧缓存还可能被误用，造成重测和跳过行为混乱。

v1.18.0 让兼容的显式 Load 或当前数据成为权威来源，Run 只排队缺失的主结果或 comparison。兼容性同时检查 macro、level、mode、F、SWA、solver、accurate 算法、distance 等；不兼容明确说明原因，不以静默从头测掩盖。

单删或全删会把当前 profile 原子保存为部分或空结果，而非只删除文件让旧缓存回退。删除项变为未完成，下次到达时重测；accurate 还删除对应贡献 pair 并重算其他 minima。CBF 单删保留必要的 pending reference，防止破坏后面已测结果的前缀；全删清除这些参考修正。删除均需确认，只影响当前配置。

### distance 从 120 自动变回 30

原因是 Load 历史 profile 时把其 `path-distance-limit` 回写到全局设置。旧 profile 使用 30，于是用户设置的 120 被覆盖。

v1.17.1 移除该自动写入。历史 distance 只作为结果元数据和缓存兼容条件；新 Run 使用外部设置，加载不匹配文件时提示差异。录制、Replay、恢复和设置回滚流程都不能再借保存值改变用户的 distance。[设置修复记录](CHANGELOG.md)、[加载校验](src/Engine.cpp)

### 中断不能把半个窗口当成完成结果

每测完一个 input 就保存，并更新显示；accurate 每完成一个 pair 保存完整 R 与行证据。临时写入再原子替换目标文件，避免正常中断留下半份 JSON。F7、结束和场景退出还会保存已完成内容。

尚未完成的二分、R 行或 comparison 不标为完成，热启动应重新测。新 solver 使用不同文件名，旧文件继续可加载展示，不能假装旧结果已经用新算法重算。原子替换与末次 flush 能降低保存风险，但不承诺任何断电或磁盘故障下绝不丢失最后尚未提交的工作。[原子写入](src/Storage.cpp)

## 场景生命周期与性能

### 暂停和编辑器试玩被当成没有关卡

曾先后出现 `Enter a live level and stop the current task first` 和 `No active gameplay scene is ready`。早期一个错误合并了无场景、任务运行和玩家死亡三种条件；随后为防旧节点崩溃，ready 判断又过度依赖 `isRunning()`。

GD 暂停会调用 PlayLayer 的 `onExit`，Cocos 因此把 running 清为 false，但关卡仍然存在且 `m_isPaused=true`。如果把这当成真的退出，暂停打开 FW 就不断销毁、重建 session，尤其影响编辑器 Save and Play。

v1.1.1 接受已初始化且确实由当前关卡持有的 running 或 paused PlayLayer；暂停保留 session generation，真正退出才撤销访问。迟到的旧场景回调忽略，同地址复用不能绕过所有权清理。WeakRef 非空重新绑定改为构造新 WeakRef，避免 SDK 旧 controller 复用缺陷。任务在暂停界面启动后等待 Resume，不在暂停时推进物理。[暂停原生证据](diagnostics/PAUSE-2026-11-18.md)、[SceneSession.hpp](src/SceneSession.hpp)

### Record 重生后严重卡顿

旧录制在每次输入回调里完整 JSON 编码并做 write-through 文件替换；练习时间线覆盖旧事件时也频繁同步保存。刚重生追上旧时间线会连续触发多次整文件写入，卡住游戏线程。

v1.5.2 使用串行后台保存 worker，最多每 0.5 秒提交一次不可变纯数据快照，合并尚未开始的旧请求。worker 不访问实时玩家或 Engine。停止、通关和退出时等待前面的保存完成，提交最终版本，避免旧后台任务反过来覆盖新文件；失败会报告并在最终保存时重试。[AsyncSave.hpp](src/AsyncSave.hpp)

### Run 渲染开销及 Save and Play 加载卡死

加速 Run 需要继续跑物理、trigger、Cocos actions、输入轮询和恢复保存，但没有必要持续绘图。v1.27.0 跳过场景遍历绘制、GL 提交和 buffer presentation，延后 marker、标签与统计重建；没有替换 Director 的物理调度。

后来编辑器 Save and Play 曾卡在加载画面。读取的单个线程快照落在 NVIDIA/OpenGL presentation 等待路径，调用链包含 FWC presentation hook；这能说明等待发生的位置，不能仅凭一个样本证明 wrapper 就是唯一根因。

v1.28.0 将相关绘图 hook 注册为默认禁用，仅加速 Run 时开启，正常游玩、编辑器加载、Replay、暂停、F8 慢速和 Stop 都退出拦截。render callback 只读原子抑制标志，不在里面切 hook、操作 WeakRef 或重建 UI。加载路径因此不再经过空闲渲染 wrapper，历史卡死是否完全解决仍需同流程实测。[main.cpp](src/main.cpp)、[加载与渲染排查](diagnostics/LONG-ACCURATE-2026-11-20.md)

2026 年 11 月 29 日用户确认 Save and Play 仍会卡死，日志确认 v1.37 已加载；此前的空闲禁用措施不足。失败进程已经退出或重启，未把新进程当作卡死现场，也没有获取新的线程快照。v1.38 彻底删除 GL clear/draw 和 `swapBuffers` hook，仅在场景节点绘制层抑制加速 Run；清屏、显示提交及驱动同步都恢复原生调用。场景初始化和退出立即清除抑制标志，绘制回调不访问 Engine/WeakRef，也不运行时启停 hook。这个改动移除了先前快照中的可疑显示路径，并不构成对本次卡死唯一根因的证明；新版仍需实际 Save and Play 复测。[Rendering.cpp](src/Rendering.cpp)

### 调试截图和实际操作窗口曾不一致

一次准备实机关卡对照时，截图与用户看到的画面不一致，窗口还存在部分超出桌面可见区域的情况。如果按桌面截图裁剪出的错误坐标去点击，就不能确认进入了哪个关卡、是否触发预期测试，也不能把后续画面当成测量证据。

调试 helper 改为按 Geometry Dash 的实际窗口句柄读取 client 区并使用 `PrintWindow`，截图失败时不拿桌面截图冒充；操作前检查前台窗口，鼠标目标还要通过 client-to-screen 和 `WindowFromPoint` 确认确实落在游戏上。相关尝试没有产出一次完成的 Test CP 实机对照，因此没有作为任何物理修复已验证的依据。[窗口 helper](tools/live-game.ps1)、[诊断准备记录](diagnostics/LONG-ACCURATE-2026-11-20.md)

## 显示问题与结果解释

这些问题不应通过修改真实测量数据解决：

| 历史现象 | 当前处理 |
| --- | --- |
| 面板超出游戏窗口 | 面板缩到 400×250，按钮与行缩小，按窗口再缩放 |
| 选过 macro 仍提示先选择 | 按关卡保存选择，进入任务前协调当前 session，分开报告缺少选择与任务占用 |
| Select 后宏列表跳回顶部 | 保存并恢复滚动位置 |
| 每页顶部 Del 消失，向下滚才出现 | 行按钮 CCMenu 使用整页实际高度和零 anchor，避免被 ScrollLayer 错误裁剪 |
| accurate 显示默认 2F+1，误以为测出巨大窗口 | 它表示尚无有效 pair 约束；>F 与忽略项不进入 marker、声音和统计 |
| CBF 颜色、ding 或计数取整不一致 | 直接对原始数值四舍五入一次，不先保留两位再取整；<0.5 单列玫红 0，1 为红色 |
| Replay 一开始就显示所有结果或计数 | 默认按实际接受 input 逐个显示、逐个加计数并闪行；可单独开启始终显示 marker |
| 通关后统计立即消失 | 保留至重试、换数据或退出场景等重置时机 |
| 数字默认带星号 | 自动标签不再显示星号，底层 original-window 标记仍保留，手工编辑可以写星号 |
| 想加文字却只能改数字 | 右侧独立 `text-override`，非空替代整个标签，字号与数字相同；不改变反馈宽度或实际结果 |
| 编辑器看不到最近测量 | 单独持久化最新展示快照，Load 和刚运行的部分结果都可更新；不是向关卡写入真实 GameObject |

数值编辑 `display-override` 与新增文字编辑 `text-override` 的语义不同：前者是原有展示数值，可能影响颜色、声音和计数；后者只替代可见字符串。真实 outcomes、windows 和 accurate R 均保留。所有新旧结果都需要结合配置和是否忽略来解释，不能仅凭标签是否出现判断数据是否保存。[WindowOverlay.cpp](src/WindowOverlay.cpp)、[EditorWindows.cpp](src/EditorWindows.cpp)、[ProfileJSON.cpp](src/ProfileJSON.cpp)

## 后续排查依据

出现新差异时，先固定 macro 内容、关卡修订、origin、CBF 路由、F、SWA、distance、fresh 和 solver。之后检查实际 queued/accepted timestamp、输入是否执行、失败属于 collision 还是 path rejection，以及是否有参考修正或自动 carry。不要仅以两位显示值不同或百分比到了 100% 下结论。

如果同前缀状态已不同，先解决复现状态，不继续把结果喂给二分或 calc。如果同状态试验稳定，但生死随偏移出现多次交替，优先检查 SWA 假设。如果比较来自不同 StartPos，分别检查原生时钟映射、基础步相位和实际状态，避免用一个常数解释所有偏差。

普通排查可开启默认关闭的 CBF measurement debug log，记录每次二分括区、iteration、实际 offset、联动 release、端点参考位置、碰撞和恢复原因；它不增加额外边界试验。完整性失败即使没有开详细 debug，也会单独保留紧凑记录。需要专门核对 checkpoint 时，Test CP 会对同一点执行 13 次有界对照，保存 fresh 与 restored、click 单独偏移与联动 release 的差异；它不把诊断 trial 写成正式 FW，也不改源宏。诊断模型通过不能替代对应关卡的实机复现。

主要原始记录为 [CHANGELOG](CHANGELOG.md)、[格式和算法约定](FORMAT.md)、[长期排查记录](diagnostics/LONG-ACCURATE-2026-11-20.md)，以及各节链接的日志提取与对比文件。保存的旧结果不会因为后续找到新 bug 自动变得正确；需要修复后的同条件重测才能判断该个例是否消失。

### 重生点的物理网格与 alignment 实验

GD 的物理循环按传入步长更新位置和碰撞。需区分接触处理与死亡判定：CBF 子步会调用 checkCollisions，但传入 ignoreDamage=true，跳过该函数中的死亡调用；通常的致死碰撞判定仍留在外层物理步。不能用子步的接触调用次数反驳 240 Hz 死亡判定的 alignment 影响。源码不能证明所有重生都会改变相位；恢复同一完整步边界、delta 余量和游戏状态，应当继续同一个物理网格。[GD 物理循环](https://github.com/camila314/gdp/blob/2.2/GJBaseGameLayer/GJBaseGameLayer_update.cpp)、[CBF v1.5.0](https://github.com/theyareonit/Click-Between-Frames/blob/v1.5.0/src/main.cpp)

普通测量的 checkpoint 原本就向下取整，并没有按 click 的小数位置保存。v1.39 明确限制在外层物理步结束后保存，恢复保存的 level clocks、currentStep 和 extraDelta。整数输入的异常与 checkpoint 是否位于整数边界是两件事：现在整数输入在原生命令结束、玩家更新之前直接执行，不进入 CBF 的零长度输入子步；非零极小偏移仍保留现有保护。新协议使用 solver25，旧文件仍按原协议读取，不能混算热启动。

alignment 仅测试第一个 click，从同一起点快照分别前进 0.00、0.01、…、0.99 帧后保存完整快照。前进的小段时间经过实际物理更新，并核对实际传给玩家的 dt；后续始终按 240 Hz 运行。输入时刻、CBF 时间戳和终点判定都使用相位后的网格。每个相位的 raw width、窗口边界、基准修正、native clock 与 extraDelta 单独保存。显示分组取一位小数；>F、无可行基准、被起点截断的窗口分开统计。实验结果不覆盖已加载的普通 profiles。

最后一跳进入本次物理尝试的通关动画即取得成功证据，不再等待冻结时钟走到 macro 尾端，也不以通关动画中的玩家位置做距离失败判定。同帧碰撞或实际死亡依旧优先。这个修复针对明确的终点判定路径，不代表已经重现用户的每一种最后一跳异常。
### CBF 的亚帧更新与原生录制策略

用户提供的 CBF master 源码通过输入 timestamp 把一个物理步拆成数段：先推进到输入，处理接触（ignoreDamage=true），再执行输入并继续剩余时间。输入位于步首时仍会通过 FLT_MIN 下限生成一个极短子步，真实的 update、碰撞和旋转调用仍可能运行；并非所有状态操作都等价于完全不更新。整数关卡帧只在它也对齐当前物理网格步首时触发这个问题。软件 macro 与二分端点会反复精确命中步首，真实人工输入则很少恰好命中。这是本 mod 对整数边界单独处理的原因，不是 CBF 给整数帧规定了另一种输入精度。[用户提供的 main.cpp](diagnostics/cbf-source-master-2026-11-29/main.cpp)

亚帧拆分还取决于玩家状态。p1NotBuffering / p2NotBuffering 只在着地、接触 orb、dash，或 wave/UFO/ship/swing 等条件下成立。一般腾空 robot 不满足条件，仍会收到 release，但只在 step.endStep 调用完整 PlayerObject::update(stepDelta)，因此松手对物理的影响不保证有亚帧精度。cube、ball、spider 的普通腾空缓冲也有类似分支；落地、碰 orb 或 dash 时可改变这个结论。斜坡另有碰撞 dt 的特殊处理，CBF 并非只改变输入采样时间、完全不触及物理流程。

v1.40 的录制和 Replay 全部关闭 CBF，保存、执行 no-CBF v3 macro；CBF fast / alignment 测量仍开启 CBF。旧 CBF macro 可查看和管理，暂时禁止执行，避免把旧小数输入静默取整。CBF 源码路径、格式和数据保留，已有 no-CBF 数据的 solver25 热启动继续有效。
### alignment 的整数截断误报和额外控制试验

2026 年 11 月 29 日的实际 alignment run 在 0.00～0.18 相位保存了 19 项结果，随后 phase0.19、click 偏移 -2.8125 时中断。源 macro 的 input #1 是 f0 release，input #2 才是 f189 的第一个 click；本轮实际 click 时刻为186.1875。FrameStart 已到186.19，玩家刚起跳，vy11.179；旧审计却传入186，漏掉这个已经执行的 click，将它与未点击、vy0 的状态比较。QPC 区间一致，native step count 为1，不能把这个差异归咎于快照恢复或后台运行。v1.41 在两个帧边界审计位置使用完整 physicsTime，回归测试重现旧误报并验证真正同前缀速度差仍被拒绝。

日志共1066次试验，其中20次正常 baseline，251次小数终点 +0 参考，499次单 input 偏移试验，296次 linked-release 试验。v0 表示只移动 click，v1 表示第一次失败后把对应 release 同移；不是每个候选固定测两次。v1.41 移除额外小数终点参考回放，复用一次正常轨迹的相邻采样作距离插值；传送/dual 切换用相邻真实状态作保守保护。只有候选碰撞仍由实际物理运行判定，默认 distance120 及用户设置不变。两种 release 方案若在死亡完整物理步之前输入历史完全一致，直接复用失败，否则继续按原规则测。

界面显示 click only / click+release shifted，alignment 显示 phase 和 first click (input #N)。新结果保存为 solver26，旧结果按原策略保留查看。源码和日志统计脚本见 diagnostics/analyze-alignment-trials.py，原游戏数据文件未改写。
### CBF 子步的 ignoreDamage 与极小偏移

2026 年 11 月 29 日进一步核对用户源码、Geode 2.2081 bindings 和本机 GeometryDash.exe：子步的 checkCollisions(player, dt, true) 最后一个参数为 ignoreDamage。它在输入之前进行接触处理，但跳过函数中的 destroyPlayer 调用；CBF 也没有用这次调用的返回值执行外层 playerTookDamage。因此“执行碰撞处理”不等于“在该子步进行通常的撞刺死亡判定”。此前没有指出 true 的含义，解释过于笼统。Robot 等不拆分的分支还会跳过额外子步处理。[绑定签名](https://github.com/geode-sdk/bindings/blob/main/bindings/2.2081/GeometryDash.bro)、[CBF v1.5.0](https://github.com/theyareonit/Click-Between-Frames/blob/v1.5.0/src/main.cpp)

普通 CBF fast 的快照位于完整物理步边界；alignment 实验的快照另有小数相位。输入位于整数步首的状态风险与快照是否按完整步保存是两件事。1e-9 帧仅约4.17e-12秒，在本次日志绝对时钟1294797.8124409秒处相加会舍回原值。1e-9秒通常可以在该 double 时钟表示，但不保证避开物理状态的量化死区。本机 setYVelocity 使用1000和 round 对小数速度舍入；以既有 cube 重力模型作说明，极小偏移仍得到零速度变化，1/256帧才跨过该示例的舍入区。模型不证明所有模式的统一阈值。

原版 CBF 队列加经验证的小正偏移，可保留其输入前接触处理顺序；当前整数直通路径省掉近零子步，但也改变这段顺序，不能宣称对全部 orb/斜坡状态已经证明等价。比较方案时需同时考虑时间可表示性、状态量化和调用顺序，不能仅凭位置差小就认为逻辑影响必然可忽略。本轮只进行只读源码/二进制/数值核对，未改变已安装算法。证据见 diagnostics/native-collision-2.2081.asm、native-set-y-velocity-2.2081.asm、analyze-cbf-small-offset.py 和对应 audit 日志。
### 1/4096 保护和场景显示位数

v1.42 按用户实验要求把非零极小 CBF 偏移保护减为1/4096帧，并保留整数边界原生命令路径。这个值不保证跨过先前讨论的速度量化零区，代码和测试不再把“跨过零区”作为该实验值的保证，也不暗中扩大保护。新测量使用solver27，旧solver25/26的1/256策略仍按原样读取和保存。二分次数没有改动，仍为12。

Frame-window marker decimal places 可选1或2，默认2；仅影响关卡及编辑器里的自动数字标签，Windows 自动数值固定两位。数字从原始宽度直接舍入，10.987930…可以显示11.0或10.99，避免先舍入后再加工。颜色、声音、统计、测量数据、F过滤均使用原有未舍入的值；用户手写数字和Text不改写。编辑器缓存持有两种显示字符串，旧缓存通过对应profile恢复精度信息并保留自定义文字，不把看起来像数字的Text当成自动标签。
## alignment 恰好落在物理边界的输入被漏算（v1.43.0）

日志 integrity-1795955342143926.json 显示：相位为 0.25、观察时间为 f185.25、检查阶段为 BeforeCbfUpdate。之前偏移 -3.75f 的试验在这个边界已经点击，玩家速度为 11.18；随后偏移 -2.8125f 的试验要到 f186.1875 才点击，此时仍在地面、速度为 0。两次 X、Y 完全相同，不是同输入历史下的物理漂移。

原因是此前所有按时间检查的阶段都只统计严格早于观察时间的输入。但边界输入在 processCommands 结束后、PlayerObject::update 之前已经直接执行，BeforeCbfUpdate 必须把恰好等于当前时间的输入也统计进去。FrameStart 仍发生在这些输入执行前，继续排除等时输入；BeforeInput 按队列顺序统计且不包含自己。此前 v1.41 修复的是小数时间被截成整数的问题，这次修复的是阶段不同导致的等号边界问题。

已用捕获的速度、标志和时间构建回归：旧代码可复现失败，修复后区分两个历史，同时仍拒绝相同历史下的真正速度变化。覆盖同时间 click/release 顺序、整数零相位边界和终点标记排除。没有放宽误差容限、关闭完整性检查或增加从头校准；solver27 与已有数据保持兼容。调试日志补充完整物理时间和实际历史，queued-time 修正为包含 alignment 相位的时间。此记录是离线日志与代码验证，尚不等于 100 相位实机复测完成。
## 二分次数与近零保护联动（v1.44.0）

CBF 二分次数现在可在设置 CBF bisection iterations 中选择 10–20，默认 16。保护幅度随本次 Run 的次数 x 固定为 `1 / 2^(x−2)` 帧，10 次对应 1/256，16 次对应 1/16384，20 次对应 1/262144。CBF fast 的 SWA、多窗口细化、额外 release 对比和 alignment 统一使用此配置；整数边界直接派发输入的处理不变。

solver28 的结果文件记录次数与保护幅度，文件名增加 -bN，并在热启动时核对配置。加载 CBF profile 会恢复保存的次数；旧 solver 的结果仍可查看、编辑，保存时保持历史次数、保护策略和原文件名，不会自动改为新公式。显示位数继续独立设置，不影响二分次数。对极小子步的游戏物理死区仍不承诺因增加二分次数而消失。
## StartPos alignment 在预热阶段立即失败（v1.45.0）

PPF 的中途录制测试在任何二分开始前就报 `CBF did not finish its control-only priming callback`。例如 ppf76 的源起点为 f22054、首个 click 为 f22087；失败记录显示 CBF 仍未预热，且没有相位结果完成。旧流程把 macro.first 同时当作来源时间和实验起点，没有明确的原生 StartPos 本地起点路径。

现在 alignment 启动时如有 StartPos，先排除后续练习点并原生重置到它，以这个实际世界状态建立完整起点快照。中途录制保留相对点击时间；从头录制的 macro 则跳过 StartPos 之前的点击。100 个相位都恢复同一个本地起点，不追求重建从关卡 0 出发的 alignment，也不修改原始 macro 或原生世界时钟。文件另存起点类型、来源帧、原生时间及 click 相对帧。

CBF 1.5 的 calculateSteps 在 GameManager 仍有编辑器引用时会强制重置 firstFrame。即使当前是独立且有效的 PlayLayer，这也会阻止预热；受控 CBF 的 getModifiedDelta 调用现在使用临时游戏上下文，只在构建队列期间隐藏该引用，返回时立即恢复。另补充新场景未调度游戏更新时的控制预热：在 CBF scheduler 已捕获受控 QPC 后仅调用 getModifiedDelta，继续冻结 actions、保留 extraDelta，不推进物理，不派发 macro，不写 CBF 内部变量。仍不能预热时保留严格报错，并记录 started、playerDied、编辑器引用和 warmup 等诊断。

离线回归覆盖两类来源起点、PPF76 捕获时间、100 个本地相位及上下文的普通路径、嵌套和异常恢复。历史日志没有这些新增场景字段，因此不能宣称每次旧失败都已唯一归因；仍需修复后在 StartPos 实机完成 100 相位复测。
## 最后一跳进入通关动画后，后续 checkpoint 重试状态改变（v1.46.0）

新日志 cbf-1795965208101881.jsonl（v1.45.0，ppf finale）显示最后的 click #637 发生在 f29971，checkpoint 为 f29956，虚拟终点为录制末尾 f30453。三次 +0 基准在约 f30212 已以 completion=true 成功；之后 -15f 的 click-only 试验失败，再试联动 release 时，在目标输入前就触发同前缀状态不同。两份失败记录中 X 从 42231.37890625 变为 42234.0625，Y 从99变为100.33496856689453，旋转也不同；再次从头重建仍重复，最终回退从头重跑时甚至在 f317 死亡。

原代码已经在通关动画入口设置 completion，但接着仍调用原生 playEndAnimationToPos。判断成功后很快恢复 checkpoint，并不保证原生通关流程所建立的后续动作也已消失。这条路径确有污染重试的风险；日志中的时间顺序支持用户的怀疑，但尚不能唯一证明每个历史状态差异都来自某一个通关 action，更没有证据确认官方自动删除了 checkpoint。

现在所有 Run 模式在原生即将启动通关动画的入口直接记录终点存活，并返回阻止原生动画和结算运行。正常与 platformer 入口都处理；同一物理步之后若仍观测到死亡，死亡优先。恢复仍延后到外层 scheduler。对当前试验之外的延迟通关请求直接拦截，不当作新试验成功。Replay、录制和普通游玩保留正常动画。终点使用原生通关决定，不用任意百分比提前跨过可能存在的末段障碍。

solver29 与旧缓存隔离，profile 及实验文件记录 completion-policy。回归采用捕获的时间与坐标，以及简单的“延迟动作在恢复后移动玩家”值模型，验证拦截能阻止这类副作用；它不模拟 GD 全部物理，不代替 PPF 最后一跳实机复测。多窗口会独立影响 SWA 二分的正确性，需要另外测试，不能解释尚未执行目标 input 时同前缀状态已经不同。
## 片段 Replay 结束后统计消失、偏移试验距离失败误触发从头重建（v1.47.0）

旧统计保留条件要求 macro.finished=true 或实际通关。正常播放一段中途停止录制的 macro，即使已经到它自己的录制末尾，也不保留统计。现在 Replay 停止时保存已走到输入的计数和其对应 Config，是否录制到通关不参与判断；后续选择或加载别的 macro/profile 不修改这份已发生的统计。原生玩家重生（包括内部 checkpoint 恢复）、退出练习模式或离开关卡清除；开始新 Replay 则从零计数。外部重生导致 stop 时明确处于 resetting 状态，避免刚清空又截取零统计。保留统计使用原本的 F 和 CBF 分组，避免加载不同配置后分组被改写。

旧 currentOutcome 在 CBF 偏移试验到达存活终点、玩家中心超出最大距离时，第一次会 requestRecovery，从头跑来重建 checkpoint。偏移本身可能合法地造成这种轨迹差异，它应按用户定义判为该候选死亡，不能凭此认定原基准或快照已损坏。现在立即设置 pathDiverged 并返回 false，由现有测量状态机从本 input 的当前 anchor 恢复，继续 release 变体或下一个偏移/二分点；不再为这种失败请求从头重建。正常不偏移的基准播放、快照恢复或输入时钟发生异常时仍保留原校准流程。

距离默认值继续为120，用户设置不会被改写。solver29 和原 profile 保持兼容。新增调试事件 endpoint-path-rejected 记录偏移、终点与实际/参考坐标，明确表示当前快照继续测量。回归覆盖片段统计快照独立性、配置变化后的分组保持，以及被距离拒绝的连续/整数候选仍能完成窗口搜索。
## 允许在加速测量时正常渲染（v1.48.0）

新增设置 Skip rendering during Run，默认开，沿用跳过场景绘制的行为。关闭后正常绘制加速测量过程，继续采用相同 batch、调度时间预算、物理步长和算法，不切入慢速 debug。设置通过已有 Engine::skipRendering 判定和原子绘制开关生效，变更时刷新积累的显示内容；没有增加 OpenGL、交换缓冲或驱动上下文 hook。Replay、录制、暂停与慢速 debug 继续正常绘制。solver29 与已有结果兼容。
## FW 标签字号过小（v1.49.0）

新增 Frame-window label size，原先固定的 .32 标签缩放作为1倍基准，默认2倍（.64），最大4倍（1.28），最小0.5倍。关卡和编辑器使用同一个绘制函数，数字、比较值以及用户 Text 一起缩放；设置变更后刷新当前标签，历史结果无需重测。圆圈/菱形的大小、Windows 列表和统计界面的字体不随这个标签设置缩放，solver29 与缓存保持兼容。
## 低帧率下移动数字难辨认：描边与固定 Replay 提示（v1.50.0）

圆圈、菱形的半径从9改为13.5，继续空心；先画黑色轮廓再画原色线条，数字及 Text 改为带黑色描边。描边字形集中在一个 batch 中，与前景字体一起缩放和淡出，避免每个标记建立八套完整字体节点。

Replay 隐藏 FW 的状态/调试信息。左侧统计的文字和计数采用 FW 标签同一字号倍率，组名后加冒号、右侧对齐，计数紧跟冒号4个坐标单位后，数字变长时不缩小字号。HUD 在小窗口或极大字号下整体适配，避免统计与提示超出屏幕。

在统计末行下方1.5倍行距处，固定显示对应颜色的 x frames，再下一行显示白色 y ms。每次走到已有可见 FW 时立即点亮，保持0.10秒后用0.80秒淡出；下一项直接覆盖上一项，即使数值相同也重新点亮。新阈值 Replay ms threshold (frames) 默认10.00帧，按0.01帧调整并归一到两位小数：frames 提示不受阈值筛选，ms 仅在实际未舍入 FW≤阈值时显示。如果新的 FW 超过阈值，旧 ms 提示立即隐藏。毫秒从相同数值直接乘1000/240换算，显示两位小数，颜色和计数继续沿用原有主窗口规则；Text 不参与数值换算。

淡出只在显示回调推进，不随240Hz物理子步累计；暂停保持淡出进度，重生/退出练习或关卡/开始新 Replay 清除提示。布局或字号刷新保留当前值及已淡出的进度。新增逻辑为显示层功能，solver29、宏输入时序、测量及已有结果缓存不变。回归覆盖30/60FPS相同时长、覆盖重置、阈值等号、舍入边界及毫秒单位格式。
## ms 提示被不满足阈值的输入打断、标记大小独立调节（v1.51.0）

frames 和 ms 改为两份独立的数值与淡出时钟。任意可见 FW 更新 frames；只有 FW≤阈值才更新 ms。比如先到3f并显示12.50ms，随后到不满足阈值的7.25f，frames 更新为7.25，但 ms 仍是12.50并沿原进度淡出；下一次满足阈值时才覆盖并重新点亮。已淡完的 ms 不会因普通输入复活。调整布局/字号仍保留各自进度，重生等生命周期事件清空两行。

新增 Circle / diamond size，范围0.5–4倍、默认1倍（原半径9）；1.5倍为上一版的半径13.5。圈和菱形保持空心与黑色边框，小尺寸同步减小线宽，文字位置随半径移动，文字字号仍由独立设置决定。关卡和编辑器同步生效，solver29 及测量结果兼容。
## ms 行附加 fp 换算（v1.52.0）

满足阈值而显示的 ms 行，后面追加 `(~x fp)`，其中 x=240/FW，两位小数。例如 FW=3 时为 `12.50 ms (~80.00 fp)`。两个换算都使用 ms 行保留的原始 FW，不使用已四舍五入的显示值，也不使用后来只更新 frames 行的其他 FW。FW=0 时显示 `(~inf fp)`。阈值、独立淡出和测量结果不变；较长的提示会参与界面宽度适配。
## Kenos 录制后 Replay 死亡，CBF 测试反复从头校准（v1.53.0）

核查对象为 2026-12-03 20:13:37–20:26:28 的 `Kenos 2-1796226430573`，no-CBF macro，647 个原始事件，CBF fast / SWA / F10 / 12 次二分 / 距离 120。证据保存在 `diagnostics/kenos-recovery-audit-2026-12-03.json`，可由同名审计脚本重新生成，未改动用户的 macro 或 profiles。

这轮实际有 16 个输入的 +0 基线碰撞死亡，触发 16 次常规恢复请求；后续寻找负偏移参考时，还需把 checkpoint 提前，增加 15 次从头重放，共重建 31 次。没有 trial-integrity-failure，没有 endpoint-path-rejected；15243 个整数边界输入和 6200 个小数输入回调的队列身份、顺序及记录的时钟区间一致。小数事件最大传输偏差约 0.000488282 帧，不能解释数帧的参考修正。

16 处重建前后的日志可见 checkpoint 状态、点击前状态、死亡位置与速度均完全一致，死亡帧也相同。例如 #155（wave，f6647）两次都死在 f6736，最后改为 +1 帧通过；#249（ship，f10081）两次都死在 f10168，改为 +1 通过；#230（该日志尚未独立记录 UFO 标志）改为 -5 才通过。因此这些恢复并未修好一份坏快照，而是在确定性的坏输入前缀上重复，再以不同参考时机找出可通过的路径。不能仅凭这一点保证所有隐藏状态都无问题，但本轮没有显示快照前后随机变化的证据。

更早的独立证据：20:30:10 与 20:30:43 两次 no-CBF Replay，均在 #142 f6290 首次偏离录制轨迹，X 差 -1.873046875、Y 差 +3.74639892578125，关卡时间和 Y 速度一致；随后均死于 f6736。这发生在第一个参考修正 #155 之前，说明故障并非只存在于 CBF 测试。玩家也确认 Replay 原本就无法通过。

配置里发现两项都启用、且快捷键相同（92）：`keybind.player.framestepper.key` 与 `keybind.syzzi.click_between_frames.toggle.key`。已按实际安装版本 v1.9.4 核对 [Eclipse CBF 开关源码](https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/tag/v1.9.4/src/hacks/Global/CBFToggle.cpp)：该开关直接修改 CBF soft-toggle。切换逐帧时有可能同时开启 CBF。旧录制器只在开始时关闭 CBF，之后依赖内部 m_cbfEnabled，不核对其他模组改变的真实设置；CBF 实际开启时仍可能写出 v3 整数帧事件，丢失小数输入时机。原 macro 的 26 个 command-end 事件集中在 f6290–6547、f7927–8308、f12680–12852，第一段与首次分歧吻合。command-end 本身不是 CBF 的证明；历史日志没有保存每次 soft-toggle 修改，因此“快捷键导致这几段实际启用 CBF”是证据很强的归因，不能声称恢复出了当时每一帧的设置历史。逐帧、变速也可能改变物理执行路径，不能仅因使用这些功能就认定它们必定有错。

v1.53.0 在外层调度、进入游戏物理前和 reset 后核对当前任务的真实输入模式。no-CBF Record / Replay 强制关闭 CBF 和原生 CBS/COS；CBF Run 按当前测量阶段保护 CBF、连续输入及 Precision Fix，并保持 physics-bypass 关闭。只改不一致的设置，记录纠正原因；不在设置监听器中递归改值，以免另一监听器再应用旧值。若输入被接受时仍检测到帧间模式，则停止录制并保存此前事件，避免把这个输入静默截断。停止任务仍恢复开始前设置。测量判定、恢复预算、solver29 和旧数据格式不变。

另外修正 CBF trace 版本号此前硬编码成 1.51.0 的问题：本轮 Geode 加载记录确认实际运行的是 1.52.0，之后日志直接读取 Mod 版本。新版保护不能还原旧文件已丢失的小数时间；保留原文件供比对，修复后重新录制会产生新的 hash 和独立测试结果。未进行游戏内复现测试。
## FW 文字被其他标记遮挡、超出屏幕顶部（v1.54.0）

此前圈和文字各自放在一个输入对应的节点里，相邻输入整组依次绘制，后画的圈仍可能盖住前一组的数字。现在所有圈／菱形先画，所有数字、比较值和自定义 Text 最后统一绘制，关卡和编辑器共用。Replay 的逐个显示仍同时控制对应文字和形状。

文字默认在标记右上角。每次绘制按当前父节点变换计算四个边角，包含字号、缩放及黑色描边；超出屏幕顶部时放到右下角，镜头移动或缩放后恢复合适位置。只改外观，不改测量、宏或保存结果。
## 天花板遮住 FW 数字，按屏幕上下半区摆放（v1.55.0）

游戏模式的天花板可能低于屏幕顶部，因此只检测文字是否超出屏幕仍可能被挡。现在每次绘制用标记中心经当前镜头变换后的屏幕 Y 判断：位于上半屏（含中线）放右下角，位于下半屏放右上角。关卡和编辑器共用，镜头移动或缩放时实时更新。保留文字在所有圈／菱形之上的分层和 Replay 逐个显示；不改测量及存储。