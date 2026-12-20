# FakerInput 源码审核

> 后续修复与实测结果见 [0.1.2 审核修复与验收](fixes-0.1.2.md)。下文保留原审核基线及历史实验，不代表这些源码缺陷仍存在于当前版本。

审核基线为 [`b62507a`](https://github.com/miaminlk/FakerInput/tree/b62507ab9ba23de63207d3e09866b59ed4d826c5)，目标为 Windows 10 x64。已逐行阅读该提交的全部 21 个跟踪文件，共 2,786 行，其中 4 个 C 文件和 7 个头文件共 1,869 行。行数含注释、空行，末行无换行也计一行。本文按连续行段记录每个逻辑块的职责、结论与证据。未改动驱动、协议或工程。

## 一、维护结论

**建议保留现有 UMDF 虚拟设备架构。** 按下和松开都提交时，实测组合键能成对送达，私有构建也验证过安装和冷启动。共用这个驱动前，需要明确谁负责松键、哪些操作需要覆盖整个桌面，以及客户端按哪种长度读写报告。

### 1.1 两个已复现现象的原因定位

两项最早由第 4.2 节的发布版隔离实验复现。源码审核结束后又做了两组独立对照。第 4.4 节记录坐标映射，第 4.5 节记录进程退出与状态恢复。所有实验都直接写入 FakerInput，没有经过 RustDesk、AHK 或网络。

| 现象 | 历史实测 | 源码证据 | 补充对照后的结论 |
|---|---|---|---|
| 写进程退出后，按键仍处于按下状态 | 分别按住 Ctrl、Alt、鼠标左键并终止写进程，10 秒后仍按下。仅重开设备无效，补发全松开报告后恢复 | [写入路径](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L395-L445)转交调用端提交的报告。[设备初始化](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L269-L329)没有注册写端退出时的复位处理，[驱动清理](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L139-L170)只停止跟踪 | **缺少对应集合的松开状态**。保持按下再退出的 18 次都残留，先松开再退出的 12 次都正常。没有定位原 RustDesk 会话的粘键原因 |
| 双屏绝对定位只能到主屏 | 副屏中心目标为 (5760,1080)，实际落在 (2880,1080)。同一桌面下 Win32 对照命中目标 | [绝对鼠标描述符](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L143-L183)只声明两轴范围 0–32767。[写入路径](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L395-L445)未按显示器换算坐标 | **Windows 按主屏映射**。绝对鼠标的原始事件只有 0x01，未含虚拟桌面位 0x02。相同原始坐标在 Win32 对照中加上虚拟桌面标志后可跨屏 |

### 1.2 本轮源码与构建审核发现

以下各项单独成立，未经因果验证，不能用来解释上表中的两个现象。

| 顺序 | 结论 | 证据 | 最小处理范围 |
|---|---|---|---|
| 先处理 | 读请求取缓冲区失败后仍执行复制，成功路径又把容量当成传输长度 | [Queue.c 420–443](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L420-L443)，本轮源码核对 | 限于这段读写配对逻辑，先保留真实失败状态，再分别核定两端完成长度 |
| 可独立修正 | 相对轴负端与头文件相差 510 | [Device.c 122](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L122) 与 [公共头 79–80](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L79-L80)，已核对编译产物 | 统一描述符与公开范围，验收正负端点 |
| 发布前说明 | 绝对鼠标有效数据长 7 字节，默认 x64 C 结构占 8 字节。API 版本字段位于偏移 4 | 本轮描述符解析及编译期断言 | 公布字段偏移和包长，保留现有接口兼容性 |
| 发布前说明 | 工程版本、驱动包版本、DLL 资源名和版本值不一致 | [工程文件](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L50)、[资源文件](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L53-L77)、实际 DLL | 统一发布元数据，协议版本单独管理 |

**本轮不建议增加常驻服务、定时清键或全局键鼠钩子。** 本仓库只包含驱动项目。配套的调用库、远程传输和安装程序不在本次代码范围内。未把输入法、远程按键采集或网络行为推断为驱动缺陷。

## 二、从一次 Ctrl+V 看驱动的职责

1. Windows 向虚拟设备提交读请求。`ReadReport` 把请求存入手动队列，等应用产生一份报告。这里排队的是**待读请求**，没有保存一串待重放的按键。
2. 调用端向控制集合写入 `0x40` 包。包内的 `0x01` 报告描述当下的修饰键和六个普通键槽位。一次普通粘贴可依次表达为「Ctrl」「Ctrl 与 V」「Ctrl」「全部松开」。
3. `WriteReport` 取走一个待读请求，复制内层报告并完成它。没有可取的读请求时，当前写调用返回框架状态。代码没有将失败的写入保留到下次，也没有证据表明这就是此前的远程粘键原因。
4. 如果第四份报告缺失，前三份中最后生效的状态仍含 Ctrl。来宾实测中，下一份明确不含 Ctrl 的完整键盘报告使系统先释放 Ctrl 再收到普通键。键盘、媒体键和两种鼠标是不同的报告，不能指望一个空键盘报告清除鼠标按钮。

**是否拦截实体键鼠？** INF 将 `WUDFRd` 注册在 `root\FakerInput` 对应的设备安装节。驱动在这个设备上使用 [UMDF HID 下层过滤架构](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/creating-umdf-hid-minidrivers)。未发现注册整个实体键盘或鼠标设备类过滤器、读取实体键鼠流的逻辑。多程序复用时，当前接口也不区分不同应用的按键所有权。两个写端交替提交完整状态时，后一个报告可改变前一个状态。并发使用尚未实测。

## 三、驱动与调用端的约定

下表按 [HID 1.11 的报告项定义](https://www.usb.org/sites/default/files/hid1_11.pdf) 计算。各报告长度均包含 1 字节 Report ID。结构体按 MSVC x64 的默认对齐测量。控制包的外层大小和内层有效长度是两个量。

| ID | 方向与内容 | 描述符字节数 | 对照结果 |
|---|---|---:|---|
| `01` | 键盘输入 | 9 | 8 个修饰位、1 字节保留区、6 个键码。普通键码范围为 0–0x65，独立修饰位不占六个槽 |
| `01` | 键盘 LED 输出 | 2 | 声明了 5 个灯位和 3 个补位。写分支未实现这个报告，不能据此认定锁定键本身无效 |
| `02` | 媒体与应用键输入 | 4 | 8 + 8 + 5 个功能位和 3 个补位，对应三个数据字节 |
| `03` | 相对鼠标输入 | 8 | 5 个按钮、3 位补位、两个 16 位有符号轴、垂直与水平滚轮。两个滚轮按有符号值解释 |
| `04` | 绝对鼠标输入 | 7 | 按钮字节、两个 16 位坐标、垂直滚轮。C 结构末尾还有 1 字节对齐填充，没有水平轮字段 |
| `40` | 厂商控制输入和输出 | 各 65 | 外层头占 2 字节，标准控制写入余 63 字节。内层键鼠报告只占其中一部分 |
| `41` | API 兼容性检查输出 | 65 | 版本结构占 8 字节，偏移 4 处为 32 位版本。当前只检查下限 |
| `42` | API 版本 Feature | 65 | 设备声明 65 字节，处理函数设置 8 字节完成长度，填写 ID 与偏移 4 处的版本。实际调用端读取行为待验证 |

### 3.1 配对读写的完成长度

以 65 字节的控制写入包住 9 字节键盘报告为例。下面四个数承担不同职责。

| 位置 | 代码的实际含义 |
|---|---|
| [Queue.c 401–410](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L401-L410) | 从 65 减去头长 2，得到剩余空间 63。内层 `ReportLength` 只与 63 比较一次 |
| [Queue.c 415–425](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L415-L425) | 取出一份待读请求，此后驱动负责完成它 |
| [Queue.c 428–435](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L428-L435) | 要求最小空间为 63，返回值中的 `bytesReturned` 是取得的缓冲区容量。没有先依据 `status` 决定能否复制，复制量仍为 63 |
| [Queue.c 437–444](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L437-L444) | 读完成报告容量，写完成报告 63。内层长度 9 没有决定复制量，外层传入的 65 也未直接用于写完成 |
| [Queue.c 446–459](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L446-L459) | 检查版本通过时设置成功状态，没有像控制写那样显式设置写完成长度 |

[WDF 的输出缓冲区说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfrequest/nf-wdfrequest-wdfrequestretrieveoutputbuffer) 区分了最低容量与返回容量。[HID 读完成](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidport/ni-hidport-ioctl_hid_read_report) 和 [HID 写完成](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidport/ni-hidport-ioctl_hid_write_report) 分别记录各自传输的字节数。

**处理建议**　取缓冲区失败时以该错误完成已取出的读请求，并把失败返回给外层写请求，由现有调度函数完成写请求。成功时只在控制入口确定一次内层有效长度，区分内层数据和外层传输。先实测现有客户端对固定包长、填充和返回值的依赖，再调整完成长度。不能把所有长度机械替换成 9。正常输入已通过实测。尚未复现这条失败分支，也没有证据把它与粘键关联起来。

### 3.2 三处易误读的约定

- **相对坐标**　`16 FF 81` 中的两字节小端有符号值为 `0x81FF`，即 −32257。若以头文件的 −32767 为准，对应数据字节应为 `01 80`。这只影响相对轴范围的声明。绝对坐标使用另一份报告。
- **绝对坐标**　最后一个有效字段 `WheelPosition` 在偏移 6。结构体的第 8 字节是填充。主、副屏定位实验使用了相同的字段布局，不能把跨屏失败归因于这个填充。当前描述符没有指定 Windows 桌面布局，扩大坐标上限也不能表达“目标是整个虚拟桌面”。
- **版本**　`0x41` 是报告 ID，十进制 65 也是外层包的字节数，两者恰好同值。版本字段前有 3 字节自然对齐间隙。不要对整份公共头统一强制单字节对齐，否则现有版本字段位置会变化。

## 四、验证记录和边界

### 4.1 本轮对审核基线的验证

| 项目 | 结果 |
|---|---|
| 源码基线 | 与 [0.1.1 版本提交](https://github.com/miaminlk/FakerInput/commit/7de5dce20e76afd8be7d7a7c089c38b0260fb714) 比较，只有 TODO.md 变化，驱动目录的 Git 树完全一致 |
| 解决方案 | 在未集成 WindowsUserModeDriver10.0 工具集的环境中，MSBuild 构建 Release x64 报 MSB8020。此项只说明环境缺少对应工具集 |
| 源码编译 | 将基线原样复制到临时目录，依次运行 TraceWPP、资源编译器、MSVC x64 和链接器。4 个 C 文件在 `/W3 /WX` 下通过，导出 `FxDriverEntryUm`。使用 UMDF 2.15 头文件和对应桩库 |
| 驱动包 | 对临时副本运行 StampInf，版本 0.1.1 展开为 0.1.1.0。Inf2Cat 的 Windows 10 x64 检查零错误、零警告。这一步未签名或安装 |
| HID 布局 | 解析 Device.c 中的数值项和公共头中的 ID。得到 367 字节，与新 DLL 内的连续字节一致。另对结构大小和关键字段偏移执行 13 个编译期断言，全部通过 |
| 工程文件 | 解决方案与工程 GUID 一致，vcxproj 和 filters 的 4 个 C 文件、7 个头、INF、RC、项目说明全部一一对应 |
| 版本跟踪 | 用 git check-ignore 抽查输出目录、对象文件和证书样例。只记录仓库自带的排除规则，不将个人 Git 配置视为项目规定 |

### 4.2 已有隔离实测的交叉验证

下面是同一驱动代码系列的历史实验。此节保留源码审核前的数据，与第 4.4、4.5 节的新实验分开统计。输入行为测试使用发布版 0.1.1，安装可行性另用带有可识别字符串和版本资源的 0.1.1.2 测试版。没有把驱动直写实验作为远程桌面全链路结论。

| 实验 | 观察 | 能说明什么 |
|---|---|---|
| Ctrl+V、Ctrl+C、Alt+左方向键 | 各 10 次按报告间隔 18 ms，100 次组合内无主动延迟。关闭测试窗口的输入法后，330/330 的事件顺序、修饰状态和后续普通键正确 | 正常成对发送没有复现粘键。默认输入法下原始消息出现 VK_PROCESSKEY 的首轮不计入通过数 |
| 原生编辑框 | 关闭窗口输入法，粘贴后跟字母 50/50。保留默认输入法，粘贴后跟数字 50/50 | 编辑框文字符合预期。没有验证所有输入法的组合输入 |
| 先全松开再关闭 | 约 0.1、1、3 秒均无残留 | 主动释放的对照组正常 |
| 按住 Ctrl 后直接关闭写端 | 3 秒后仍按下，普通 A 被当作 Ctrl+A | 关闭句柄不等价于主动释放 |
| 分别按住 Ctrl、Alt、鼠标左键再终止写进程 | 三个独立场景均在 10 秒时仍按下。仅重新打开设备无效，发送对应的空状态后恢复 | 单次复现，10 秒是观察上限。不能推断其后会永久保持 |
| 保持写端打开，只漏发最后的 Ctrl 或 Alt 松开 | 10 秒时仍按下。下一份不含修饰键的完整 A 报告先产生松键，再得到普通 a | 能解释缺失状态的后果，不能证明缺失发生在哪一层 |
| 双 4K 横向扩展，左屏为主屏 | 归一化副屏中心 (5760,1080) 后实际为 (2880,1080)。整个桌面右下角 (7679,2159) 实际为 (3839,2159)。[Win32 虚拟桌面对照](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-mouseinput)命中原目标 | 这组环境中，完整数值范围仍只落在主屏。另有从非零位置发往 (0,0) 时未移动的样本，不计作准确命中 |
| 私有构建安装和冷启动 | 来宾信任专用签名证书，代码完整性启用，内核调试与测试签名关闭。清除旧包后安装成功。冷启动后核对 DLL 哈希、HID 产品名、设备状态和键鼠输入 | 只证明这组安装条件可行。WMI 的 IsSigned 为 False，而目录验签通过。不能推出已通过 WHQL 或任意系统免配置安装 |

### 4.3 修改前的验收标准

- **报告配对**　针对一份键盘报告和两种鼠标报告分别记录外层写入长度、内层有效字节、实际读写完成量和调用端结果。保持原调用端兼容，并确认一次请求只有一次完成。参考 [WDF 请求转交](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfrequest/nf-wdfrequest-wdfrequestforwardtoioqueue) 与 [完成信息](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfrequest/nf-wdfrequest-wdfrequestcompletewithinformation)。
- **松键**　正常长按期间不应凭超时松开。业务连接断开和整个写进程消失须分开验证。仅用同一进程的退出清理不能覆盖后者。
- **绝对定位**　主屏中心、边界两侧、副屏中心及远端角点分别核对系统实际位置。两台显示器与多个独立指针是不同测试项。
- **按需验证**　[当前状态查询和连续读取](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/obtaining-hid-reports)语义不同。接入方使用这些接口前，应分别实测当前状态查询、LED 回报、水平轮和多进程写入。当前不据此添加缓存、锁或后台线程。

### 4.4 补充实测 · 绝对坐标的映射范围

**定位结果**　Windows 接收到的绝对鼠标输入只指定了主屏映射。来自 FakerInput 的原始坐标已经到达整个 16 位数值范围，缺少的是将这个范围映射到整个虚拟桌面的标志。

两台独立的 Windows 10 x64 19045 虚拟机安装同一份 [FakerInput 0.1.1 发布包](https://github.com/Ryochan7/FakerInput/releases/tag/v0.1.1)。设备版本为 0.1.1.0。通过即插即用设备信息核对到绝对鼠标集合 COL04 使用 `mouhid` 服务。每块屏幕为 3840×2160，主屏原点为 (0,0)。一台测试单屏和右副屏，另一台测试左副屏和上副屏。

**一次对照如何进行**

1. 对每条路径都先把光标放回 (850,700)。测试程序向设备发送 ID 为 0x04 的绝对鼠标报告，用前台窗口的 WM_INPUT 读取设备来源、标志和原始 X/Y，用 GetCursorPos 独立读取落点。
2. 取上一步实际观测到的原始 X/Y，原样交给两次 Win32 SendInput。两次都设置 MOVE 与 ABSOLUTE，仅第二次加入 `MOUSEEVENTF_VIRTUALDESK`。同时记录这两次对照的 WM_INPUT 和实际落点。
3. 保持外层写入 65 字节，内层长度字段分别写 7 和 8，其他数据相同，尾部补零。每种布局用 10 组不同坐标，另重复 2 组，得到 12 对、24 次配对实验。四种布局总计 96 次，每次均有两条 Win32 对照。

| 数据路径 | Win32 发送标志 | 实测 RAWMOUSE.usFlags | 映射范围 |
|---|---|---|---|
| FakerInput 绝对鼠标集合 | 不适用 | 0x01 | 主屏 |
| Win32 绝对移动 | 0x8001 | 0x01 | 主屏 |
| Win32 绝对移动加虚拟桌面 | 0xC001 | 0x03 | 整个虚拟桌面 |

[RAWMOUSE 定义](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-rawmouse)中，0x01 为绝对移动，0x02 为 `MOUSE_VIRTUAL_DESKTOP`。后者对应 [Win32 MOUSEINPUT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-mouseinput) 的 0x4000。它们属于不同接口，不能把这些标志写到 HID 按钮字段。

| 布局 | HID 输入 | 三路共同的原始坐标 | FakerInput 落点 | 仅主屏对照 | 整个桌面对照 |
|---|---|---|---|---|---|
| 单屏 | (24576,16384) | (49152,32768) | (2880,1080) | (2880,1080) | (2880,1080) |
| 右副屏 | (24576,16384) | (49152,32768) | (2880,1080) | (2880,1080) | (5760,1080) |
| 左副屏 | (8192,16384) | (16384,32768) | (960,1080) | (960,1080) | (−1920,1080) |
| 上副屏 | (16384,8192) | (32768,16384) | (1920,540) | (1920,540) | (1920,−1080) |
| 右副屏右下角 | (32767,32767) | (65535,65535) | (3839,2159) | (3839,2159) | (7679,2159) |

- 96/96 次三路原始坐标一致，标志组合均如上表。48/48 对长度字段为 7 和 8 的实验中，设备原始数据与落点一致。
- 排除精确的 (0,0) 后，88/88 次 FakerInput 落点与主屏对照一致，其中 66 次在双屏布局中。整个桌面对照共有 28 次进入副屏，FakerInput 在相同的 28 次中均落在主屏。
- 用各自映射区域的原点与宽高计算，88 次均符合 `原点 + floor(原始坐标 × 轴向尺寸 / 65536)`。这是本次样本核对所用公式。切换布局时，FakerInput 的结果一直符合主屏宽高，修改 Win32 标志则能改变映射区域。
- 另有 8 次精确的 (0,0) 输入。每次都收到设备原始 (0,0)，但光标保持在 (850,700)。相邻 HID 值 (1,1) 则能到达主屏 (0,0)。这在单屏也能复现，单独记录，零值不移动的内部原因尚未定位。

**证据边界**　[Windows HID 映射器](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/keyboard-and-mouse-hid-client-drivers)将 HID 用途转换成鼠标命令。实测定位到 Windows 鼠标事件的映射语义，能解释为何副屏不可达。未在内核中跟踪究竟哪条指令决定了标志，也没有验证改变 FakerInput 描述符就能设置该标志。当前证据不支持改动 7/8 字节填充或仅放大坐标数值来解决跨屏问题。

### 4.5 补充实测 · 谁负责松开按键

**定位结果**　导致残留的直接条件是最后一份生效的报告仍含按下状态，随后没有同类报告把它清除。正常关闭与强制终止均能复现。进程被强制终止，但事先提交了松开状态时，没有粘连。

每台虚拟机都用独立写进程执行三种动作。键盘组发 Ctrl+V 或 Alt+左方向键，并先松开 V 或左方向键。鼠标组在相对鼠标集合按住左键。观察进程先验证目标键确实处于按下状态，再控制写进程是否先松开、正常关闭或被终止。通过 GetAsyncKeyState、测试窗口收到的按键消息和后续普通 A 的结果交叉核对。

| 写端结束前 | 结束方式 | 两台合计 | 末次采样仍按下 |
|---|---|---:|---:|
| 显式松开 | 正常关闭 | 6 | 0/6，约 2 秒 |
| 保持按下 | 正常关闭 | 6 | 6/6，约 2 秒 |
| 显式松开 | 强制终止 | 6 | 0/6，约 10 秒 |
| 保持按下 | 强制终止 | 12 | 12/12，约 10 秒 |

最后一行包含两轮独立重复。其余每行均为两台机器各测三种动作。2 秒和 10 秒是观察上限。

在 18 次有残留的实验中，只重开设备并完成版本握手，18 次仍残留。键盘残留时发送中性鼠标报告、鼠标残留时发送空键盘报告，18 次仍残留。更新对应集合的状态后，18 次全部恢复。Ctrl 残留的 6 次中，额外输入的 A 都带有 Ctrl，窗口收到字符码 1。恢复后普通 a 的字符码为 97。

两台机器使用不同的键盘恢复方法。第一台发送空键盘报告，第二台直接发送不带修饰键的 A，再松开 A。第二台收到的顺序是修饰键弹起、A 按下、普通 a、A 弹起。鼠标恢复均使用相对鼠标集合的空按钮报告。

**证据边界**　结合第 1.1 节的源码，写端离开时缺少主动复位，重新打开也不会替代同一集合的状态更新。本实验未区分残留状态具体保存在 Windows 的哪个内部对象。测试没有经过远程传输或输入法热键拦截，不能据此判断原 RustDesk 会话的松开事件丢在哪一层。

## 五、逐文件审核记录

共 **164 个连续行段**。每段覆盖其间的注释和空行，行号链接固定到审核提交。本节为代码审阅。运行测试仅限第四节列明的场景。

### 5.1 驱动入口和设备注册

#### [FakerInput/Driver.c](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–22](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L1-L22) | 入口依赖 | 包含统一头和 WPP 生成的 `driver.tmh`，直接编译前要先运行 TraceWPP。 |
| [23–56](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L23-L56) | DriverEntry 参数与本地配置 | 接收驱动对象和注册表路径，初始化所需的三个局部变量在后续宏及创建调用中赋值。 |
| [57–68](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L57-L68) | 跟踪初始化 | UMDF 2.0 分支用应用名，2.15 走双参数形式。跟踪宏和生成配置要匹配。 |
| [69–79](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L69-L79) | 回调注册 | 登记驱动对象清理和新设备回调。清理发生在驱动对象销毁时，调用端退出不会自动走到这里。 |
| [80–100](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L80-L100) | 创建与失败返回 | WdfDriverCreate 成功交给框架管理，失败立即清理跟踪并原样返回状态。 |
| [101–138](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L101-L138) | FakerInputEvtDeviceAdd | 把 DeviceInit 交给 FakerInputCreateDevice，返回实际结果。没有额外的设备重试或状态缓存。 |
| [139–170](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.c#L139-L170) | 驱动清理 | 按 UMDF 版本停止跟踪。没有保存按键状态，也没有发送复位报告。 |

#### [FakerInput/Driver.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–22](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.h#L1-L22) | 头文件入口 | 引入 Windows、WDF 和 GUID 定义宏。各 C 文件共享同一组定义。 |
| [23–28](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.h#L23-L28) | 内部依赖 | 先取得设备上下文类型，再引入报告、队列和跟踪声明。 |
| [29–41](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Driver.h#L29-L41) | 入口原型 | WDF 的三个回调类型与实现一致。 |

### 5.2 描述符、设备对象和公共数据

#### [FakerInput/Device.c](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–24](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L1-L24) | 静态报告描述符 | 从同一个字节数组发布六个应用集合。报告编号来自公共头。 |
| [25–36](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L25-L36) | 键盘与修饰位 | Usage E0–E7 逐位对应左右 Ctrl、Shift、Alt 和 GUI。 |
| [37–39](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L37-L39) | 键盘保留字节 | 固定占 8 位，与键盘结构的 Reserved 一致。 |
| [40–48](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L40-L48) | 键盘 LED 输出 | 5 个灯位和 3 个补位组成 1 字节。Queue.c 的写分支没有处理键盘 ID。 |
| [49–57](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L49-L57) | 普通键数组 | 6 个 8 位槽位，逻辑及用途上限均为 0x65。六键之外不含额外普通键槽位。 |
| [58–77](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L58-L77) | 媒体键第一组 | 8 位承载换曲、停止、播放、静音、音量、弹出等操作。 |
| [78–87](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L78-L87) | 媒体键第二组 | 8 位承载浏览、计算器、搜索、首页、后退和前进等功能。 |
| [88–97](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L88-L97) | 媒体键第三组 | 5 位功能加 3 位常量，三组正好对应 3 个数据字节。 |
| [98–118](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L98-L118) | 相对鼠标按钮 | 独立鼠标集合。按钮 1–5 共用一个字节，剩余 3 位作填充。 |
| [119–126](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L119-L126) | 相对 X/Y | 两轴都为 16 位相对值。第 122 行的实际下限与注释和公共头不一致，见 3.2。 |
| [127–133](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L127-L133) | 相对鼠标垂直滚轮 | 8 位，逻辑范围 −127 到 127。头文件用 BYTE 存储，调用端需保留负数的位模式。 |
| [134–142](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L134-L142) | 相对鼠标水平滚轮 | Consumer 页的 AC Pan，继承计数 1。关闭 Pointer 和 Mouse 两层集合。 |
| [143–161](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L143-L161) | 绝对鼠标按钮 | 另一独立集合，五键布局与相对鼠标相同。两份按钮报告分开，使用哪一份由写端决定。 |
| [162–174](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L162-L174) | 绝对 X/Y | 两轴各 16 位，逻辑范围 0–32767。单位和指数在此设置，未编码屏幕编号或虚拟桌面区域。 |
| [175–184](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L175-L184) | 绝对鼠标滚轮 | 仅有相对垂直滚轮，前面的单位与指数仍生效。没有实测证据将这些元数据与坐标偏差关联。 |
| [185–202](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L185-L202) | 控制集合 | 厂商页用途 1。输入和输出分别声明 64 字节数据加 ID，作为控制写的外层传输。 |
| [203–215](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L203-L215) | 版本检查集合 | 厂商页用途 2。输出 ID 0x41，允许传输 64 字节数据。 |
| [216–222](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L216-L222) | 版本查询 | 同一集合用 Feature ID 0x42。字段所占空间与整个 Feature 容量要区分。 |
| [223–240](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L223-L240) | 设备的 HID 描述符 | 长度 9，只有一份报告描述符，长度由 sizeof 自动跟随数组。本轮实测数组为 367 字节。 |
| [241–277](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L241-L277) | 创建设备 | 将本设备标成 WDF 过滤器，指定设备上下文并调用 WdfDeviceCreate。后续没有重用已交给 WDF 的 DeviceInit。 |
| [278–300](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L278-L300) | 设备属性 | 取得上下文并写入设备句柄、VID、PID 和硬件版本。硬件版本来自 Device.h。 |
| [301–317](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L301-L317) | 设备接口及队列 | 仅在设备接口创建成功后初始化队列。接口和队列错误都能通过 status 传回。 |
| [318–333](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L318-L333) | 绑定描述符 | 将静态 HID 描述符和数组地址放入上下文。注释提及注册表，实际只引用编译时数组。 |
| [334–370](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L334-L370) | 回复固定数据 | RequestCopyFromBuffer 取得输出内存，失败时返回对应状态。 |
| [371–378](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L371-L378) | 固定数据容量 | 比较目标容量和要回复的字节数，长度不够时不继续复制。 |
| [379–390](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.c#L379-L390) | 固定数据完成信息 | 按实际内容长度复制并设置完成字节数。与 Queue.c 读取路径可直接对照。 |

#### [FakerInput/Device.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–25](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h#L1-L25) | 类型来源 | 依赖 WDK 的 hidport.h，引入公有标识与字符串。描述符元素为单字节。 |
| [26–46](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h#L26-L46) | 设备上下文 | 含两个队列、属性和描述符等。没有进程、会话或最后按键状态字段。 |
| [47–64](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h#L47-L64) | 设备和复制入口 | 声明创建设备及固定数据回复函数，长度的静态标注与实现用途一致。 |
| [65–78](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h#L65-L78) | 读写请求转换 | 读写转换位于 util.c。第 77 行 EXTERN_C_END 在本头内没有配对的开始宏。当前 C 构建通过，未把 C++ 直接包含列为需求。 |
| [79–91](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Device.h#L79-L91) | 设备与协议版本 | 设备版本为 0x0002，最低 API 版本为 1。分别用于设备属性和握手。 |

#### [FakerInput/Public.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Public.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–28](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Public.h#L1-L28) | 接口标识 | 定义供 WdfDeviceCreateDeviceInterface 注册的 GUID。它不等同于 HID 报告 ID。 |
| [29–36](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Public.h#L29-L36) | 设备字符串 | 厂商、产品、序列号及索引 5 的描述。序列号为固定字串，不能用来判断安装包是否更新。 |

#### [FakerInput/Trace.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Trace.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–35](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Trace.h#L1-L35) | 跟踪分组 | 一个 WPP 控制 GUID，分通用、驱动、设备、队列四组。 |
| [36–49](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Trace.h#L36-L49) | 级别与标记 | 两种宏参数顺序最后都经过相同的级别和标记判断。 |
| [50–58](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Trace.h#L50-L58) | 生成配置 | Trace 和 TraceEvents 的注释由 TraceWPP 扫描，有构建用途。 |
| [59–67](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Trace.h#L59-L67) | 兼容标识 | 只在 UMDF 2.0 分支使用旧式字符串。2.15 构建走 Driver.c 的另一分支。 |

### 5.3 应用与驱动共用的报告

#### [FakerInput/fakerinputcommon.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–19](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L1-L19) | 报告号与常量 | 四种输入 ID、控制写、版本写和 Feature 各自对应 Device.c 的条目。控制报告总长为 0x41。 |
| [20–30](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L20-L30) | 控制头 | 两个 BYTE 分别为外层 ID 和内层长度，数据从偏移 2 开始。 |
| [31–45](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L31-L45) | 键盘常量 | 左右修饰位的排列与描述符一致。6 个普通键槽位由 KBD_KEY_CODES 决定。 |
| [46–62](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L46-L62) | 键盘结构 | ID、修饰位、保留字节、键码数组，偏移依次为 0、1、2、3。总长 9。 |
| [63–74](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L63-L74) | 扩展键结构 | ID 后三个 BYTE，包含第三组的保留位。总长 4。 |
| [75–81](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L75-L81) | 相对范围 | 负端常量为 −32767，和描述符不符。正端一致。 |
| [82–99](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L82-L99) | 相对结构 | 两轴是 SHORT，两个滚轮在偏移 6、7。总长 8。 |
| [100–117](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L100-L117) | 绝对结构 | 两轴是 USHORT。最后一个有效字节在偏移 6，偏移 7 为结构体填充。注释中的水平轮不参与编译。 |
| [118–126](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L118-L126) | 版本检查结构 | BYTE 后 UINT32 自然对齐，ApiVersion 位于偏移 4，结构长 8。 |
| [127–136](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/fakerinputcommon.h#L127-L136) | 版本查询结构 | 布局与检查结构一致，作用方向相反。结构体大小不能替代描述符声明的 Feature 容量。 |

### 5.4 请求派发与读写配对

#### [FakerInput/Queue.c](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–50](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L1-L50) | 队列初始化入口 | 函数实际返回 NTSTATUS，旧注释写 VOID。取用的是 DeviceGetContext，不分配注释所说的 QUEUE_CONTEXT。 |
| [51–64](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L51-L64) | 默认队列策略 | 使用并行派发，只注册 EvtIoDeviceControl。第 63 行的 EvtIoStop 未启用。并行本身不能证明有乱序。 |
| [65–78](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L65-L78) | 创建默认队列 | 失败立即返回，成功将队列存在设备上下文中。没有依赖占位队列字段。 |
| [79–99](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L79-L99) | 创建手动队列 | 独立队列存放挂起的读请求。创建失败可被设备初始化调用方感知。 |
| [100–149](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L100-L149) | IOCTL 调度入口 | 默认由外层完成，按队列取得设备上下文。请求长度交给各具体处理函数读取。 |
| [150–158](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L150-L158) | 设备描述符请求 | 使用 bLength 复制固定描述符，调用 Device.c 的统一回复函数。 |
| [159–167](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L159-L167) | 设备属性请求 | 按 HID_DEVICE_ATTRIBUTES 的结构长度回复已初始化的属性。 |
| [168–176](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L168-L176) | 报告描述符请求 | 使用 DescriptorList[0].wReportLength，来源和数组的 sizeof 一致。 |
| [177–185](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L177-L185) | 读报告与取当前输入 | 两个请求都排入手动队列。没有按查询 ID 保存并返回当前状态。不能把 GetInputReport 当成即时快照。 |
| [186–193](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L186-L193) | 写报告与设置输出 | 共用 WriteReport。内层解释集中在一个位置，避免在调度层再做相同判断。 |
| [194–197](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L194-L197) | Feature 查询 | 只接入 GET_FEATURE。没有相应的 SET_FEATURE 路径。 |
| [198–205](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L198-L205) | 字符串请求 | 普通字符串和索引字符串分别送到两个处理函数。 |
| [206–223](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L206-L223) | 默认返回与完成 | 未知 IOCTL 返回 STATUS_NOT_IMPLEMENTED。只在 completeRequest 为真时完成当前请求，挂起读不在此重复完成。 |
| [224–297](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L224-L297) | 已注释的 EvtIoStop 模板 | 整段不参与编译。文字描述设备电源切换，不具备检测远程会话断开或客户端退出的作用。 |
| [298–338](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L298-L338) | ReadReport 入口 | 没有读取键盘硬件。接收操作系统提交给该虚拟设备的读请求，并准备转交队列。 |
| [339–352](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L339-L352) | 读请求归属 | 转交成功，外层不再完成。失败时将完成权留在外层。与 216–219 行配合正确。 |
| [353–391](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L353-L391) | WriteReport 入口 | 使用 util.c 取得本次写入的报告号、数据和实际缓冲区长度，转换失败直接返回。 |
| [392–402](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L392-L402) | 控制包拆分 | 从控制包大小减去两字节头，得到可用空间。读取头以前没有在这一分支先确认头长。正常固定包已有足够空间。 |
| [403–414](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L403-L414) | 内层长度 | 只检查声明长度是否大于可用空间。声明长度不参与后续复制。应在这一处明确接受的内层报告格式。 |
| [415–426](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L415-L426) | 配对读取 | 跳过头取得数据起点，从手动队列取一个读请求。失败直接返回，本次写入没有在驱动内排队等待下一次读取。 |
| [427–436](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L427-L436) | 取得目标并复制 | 第 428 行保留取缓冲区的返回状态，第 433 行未根据该状态决定是否复制。先处理该返回值是本轮最明确的局部修改点。 |
| [437–445](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L437-L445) | 配对完成 | 读请求的 Information 使用 bytesReturned，实际是缓冲区容量。写请求使用扣头后的空间。两个请求应分别记录真实传输量，见 3.1。 |
| [446–461](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L446-L461) | 版本下限 | 读取对齐后的 ApiVersion，与最低版本比较。只有小于下限才失败。版本通过不代表完成了双向协商，驱动没有存储协商结果。 |
| [462–472](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L462-L472) | 未知写报告 | 默认返回 STATUS_INVALID_PARAMETER。包括未单独处理的键盘 LED 输出 ID。 |
| [473–497](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L473-L497) | GetFeatureReport 入口 | 读取 ID 和输出区，转换失败时原样返回。当前实现不依赖设备上下文。 |
| [498–511](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L498-L511) | 版本回复 | 填写第 0 字节及版本字段，按结构体 8 字节完成。未使用返回的容量来确认结构体大小，未显式填写中间 3 字节。合法的标准 65 字节 Feature 容量足够。 |
| [512–519](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L512-L519) | 其他 Feature | 未知 ID 返回 STATUS_INVALID_PARAMETER，已识别 ID 沿用成功的转换状态。 |
| [520–559](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L520-L559) | GetStringId 取输入 | 返回的是 mshidumdf 传入的打包字符串编号及语言，不是从键盘读取的文本。 |
| [560–585](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L560-L585) | 拆分字符串编号 | 读取 ULONG 前检查了大小。低 16 位是编号，高 16 位是语言。两个字符串处理函数共享这个入口。 |
| [586–618](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L586-L618) | 索引字符串入口 | 先取得索引，不区分语言。仅在取值成功后使用索引。 |
| [619–631](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L619-L631) | 索引 5 | 只接受 Public.h 的设备描述索引，其他索引失败。按整个宽字符串数组的字节数复制。 |
| [632–666](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L632-L666) | 普通字符串入口 | 同样使用 GetStringId，取值失败直接返回。 |
| [667–689](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.c#L667-L689) | 普通字符串选择 | 厂商、产品、序列号分别使用常量及其 sizeof，包含终止符。未识别编号失败。产品字符串曾在自编译版重启后读回。 |

#### [FakerInput/Queue.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–21](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h#L1-L21) | 头文件约定 | 依赖 Driver.h 提供的 WDF 类型和 Device.h 的上下文。 |
| [22–33](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h#L22-L33) | 占位结构 | PrivateDeviceData 和 QueueGetContext 只在声明中出现。实际队列创建没有附加这个上下文。无运行影响。 |
| [34–45](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h#L34-L45) | 初始化和回调 | EvtIoDeviceControl 已注册。EvtIoStop 只有声明，注册和函数体均已注释。 |
| [46–65](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h#L46-L65) | 报告入口 | ReadReport 额外传出完成责任，WriteReport 和 GetFeatureReport 的当前请求由调用方完成。 |
| [66–85](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/Queue.h#L66-L85) | 字符串入口 | 分开声明普通字符串、索引字符串和公用编号解析，定义匹配。 |

#### [FakerInput/util.c](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–40](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L1-L40) | UMDF 数据转换约定 | 文件保留原有来源声明。mshidumdf 将带指针的传输包拆成两个缓冲区，读写方向取 ID 的方法不同。 |
| [41–64](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L41-L64) | 设备到应用 | 转换函数准备从输入侧取编号、从输出侧取接收区。本仓在 Feature 查询中使用。 |
| [65–80](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L65-L80) | 读方向 ID | 取得输入内存，检查至少一个字节，再取首字节。错误在转换处返回。 |
| [81–97](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L81-L97) | 读方向数据 | 取得输出指针和容量交给调用者。转换成功只能说明拿到了内存，具体回复长度由调用者决定。 |
| [98–124](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L98-L124) | 应用到设备 | 写方向按 UMDF 的报告转换约定，从输出缓冲区的长度获取报告号。不能改成直接读取输出区首字节。 |
| [125–135](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L125-L135) | 写方向 ID | 取得输出内存长度并转换为 UCHAR，构造传输包的 reportId。 |
| [136–150](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/util.c#L136-L150) | 写方向数据 | 取得输入内存和长度，转换为 HID_XFER_PACKET 字段。保持传输层转换职责，控制头与版本格式交给 Queue.c。 |

### 5.5 安装、构建和资源

#### [FakerInput/FakerInput.inf](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–14](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L1-L14) | 包身份 | System 设备类，声明 CAT 和 PnP 锁定。DriverVer 是等待 StampInf 填充的模板。 |
| [15–27](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L15-L27) | 匹配与注册范围 | 按架构匹配 root\FakerInput。类安装段已注释，未将过滤器注册到全体实体键盘或鼠标。 |
| [28–41](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L28-L41) | 文件与硬件设置 | 来源文件为 FakerInput.dll，安装段引用复制列表。硬件节指定设备级 AddReg。 |
| [42–49](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L42-L49) | 系统服务依赖 | WUDFRd 负责用户模式驱动反射，mshidumdf 为关联服务。附加安装器段已注释。 |
| [50–62](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L50-L62) | UMDF 配置 | 登记 FakerInput 服务、调用策略和优先级。库版本由构建工具填入，二进制位于驱动目录的 UMDF 子目录。 |
| [63–75](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L63-L75) | 系统组件 | mshidumdf.sys 与 WUDFRd.sys 由系统提供。此项目没有编译额外的内核 SYS 文件。 |
| [76–78](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L76-L78) | 设备级过滤 | 在设备自己的硬件注册项追加 WUDFRd。与 Device.c 272 的 WDF 调用一致。 |
| [79–87](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L79-L87) | 文件落点 | 复制目标为目录编号 12 下的 UMDF。包内文件名为 FakerInput.dll，与资源中的原始文件名不同。 |
| [88–94](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.inf#L88-L94) | 可见名称 | 提供者、制造商、磁盘和设备描述供安装使用。提供者文本不能用来证明目录签名或实际加载的 DLL 身份。 |

#### [FakerInput.sln](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput.sln)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–8](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput.sln#L1-L8) | 解决方案入口 | 引用一个 C++ 工程，项目标识与 vcxproj 对应。解决方案格式与文件中的 IDE 版本记录不能证明当前工具集已就绪。 |
| [9–15](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput.sln#L9-L15) | 配置矩阵 | 提供 x86 和 x64 的 Debug、Release 组合。审核验证使用 Release 与 x64。 |
| [16–28](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput.sln#L16-L28) | 项目映射 | x86 映射到 Win32，x64 映射到 x64。各组合都有构建和部署映射。 |
| [29–35](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput.sln#L29-L35) | 解决方案属性 | 控制节点显示和解决方案标识，不增加第二个项目或安装逻辑。 |

#### [FakerInput/FakerInput.vcxproj](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–20](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L1-L20) | 工程与平台 | 列出四套配置，和解决方案相符。 |
| [21–41](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L21-L41) | 编译输入 | 列入 4 个 C 文件、7 个头文件、1 个 INF 和模板说明。资源脚本在 185 行单列。 |
| [42–51](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L42-L51) | 默认值 | 无外部平台属性时回落到 Win32，版本为 0.1.1。构建目标为 x64 时应显式选择。 |
| [52–72](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L52-L72) | 工具集 | 四套配置均指定 WindowsUserModeDriver10.0，目标为 Universal 动态库。依赖 VS 与 WDK 的工具集集成。 |
| [73–95](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L73-L95) | 驱动目标 | Windows 10，UMDF 主版本 2。工程没有在这里锁定次版本。Release 打开全程序优化。 |
| [96–101](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L96-L101) | 属性导入 | 常规 C++ 属性和有条件的用户属性表属于外部构建输入。 |
| [102–114](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L102-L114) | 调试器配置 | 使用远程调试器属性，x64 Release 另关闭结构化输出。这些设置不代表目标系统启动时已开启调试。 |
| [115–125](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L115-L125) | Win32 Debug | 启用 WPP、扫描 Trace.h 并引入 DDK 目录。保留默认链接依赖。 |
| [126–142](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L126-L142) | Win32 Release | 启用速度优化、链接时优化并把项目版本交给 INF 工具。未实编这个平台。 |
| [143–156](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L143-L156) | x64 Debug | WPP 和 DDK 路径配置齐全，INF 使用工程版本，签名摘要指定 SHA-256。未实编 Debug。 |
| [157–168](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L157-L168) | x64 Release 编译 | 启用 WPP、速度和全程序优化，关闭调试信息。手动构建验证了源文件可编译，不声称与此处每个开关相同。 |
| [169–180](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L169-L180) | x64 Release 链接及签名 | 关闭生成调试信息，指定链接时优化、INF 版本和 SHA-256。摘要算法不能代替发布者证书。 |
| [181–190](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj#L181-L190) | 打包和目标导入 | 打包目标 DLL，编译资源，导入标准 C++ 目标。未见 MSI 或客户端库构建目标。 |

#### [FakerInput/FakerInput.vcxproj.filters](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–20](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters#L1-L20) | 资源管理器分组 | 定义源码、头文件、资源和驱动文件四组。此处的 Filter 仅影响 IDE 显示。 |
| [21–29](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters#L21-L29) | 说明及 INF | 模板说明和安装文件路径与工程对应。 |
| [30–52](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters#L30-L52) | 头文件映射 | 7 个头文件均在工程中，无额外编译单元。 |
| [53–66](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters#L53-L66) | 源码映射 | 4 个 C 文件逐一对应 ClCompile 项。 |
| [67–71](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.vcxproj.filters#L67-L71) | 资源映射 | 只列入同一个版本资源脚本。 |

#### [FakerInput/FakerInput.rc](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–17](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L1-L17) | 资源依赖 | 实际包含 resource.h 和 winres.h。 |
| [18–47](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L18-L47) | 语言与设计器 | 英文资源使用 1252 代码页。resource1.h 仅出现在设计器 TEXTINCLUDE 字符串中，实际资源编译成功。 |
| [48–64](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L48-L64) | 固定版本字段 | 文件和产品均为 0.0.0.1，类型为 DLL，调试标志受构建配置控制。 |
| [65–79](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L65-L79) | 字符串版本 | 同样写 0.0.0.1，内部名与原始名均为 FakerInp.dll。已从实际编译的资源读回。 |
| [80–100](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/FakerInput.rc#L80-L100) | 翻译表及结尾 | 语言和字符集映射对应上面的字符串块，末尾无附加资源。 |

#### [FakerInput/resource.h](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/resource.h)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–6](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/resource.h#L1-L6) | 用途 | 说明这是资源编辑器生成的头文件。 |
| [7–14](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/resource.h#L7-L14) | 资源编号 | 四个下一个可用编号仅供资源编辑器使用，与 HID 报告 ID 无关。 |

### 5.6 说明文件和版本跟踪

#### [README.md](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/README.md)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/README.md#L1) | 项目入口 | 只有项目名，未声明构建、安装或调用步骤。不能据此假设仓库自带 SDK。 |

#### [TODO.md](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/TODO.md)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–4](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/TODO.md#L1-L4) | 设备行为 | 断开清键条目被划去。作者记录了实现限制，没有对应复位代码。多个独立绝对指针与一只鼠标跨多个显示器是两项不同需求。 |
| [5–7](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/TODO.md#L5-L7) | 构建事项 | 跟踪与接口 GUID 已有代码。VS 2026 的工程适配仍在待办中。 |
| [8–10](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/TODO.md#L8-L10) | 版本与发行事项 | Feature、发布及版本条目已划去。读设备版本和读协议版本使用不同入口，仍须按实际字段判断。 |

#### [FakerInput/ReadMe.txt](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/ReadMe.txt)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–6](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/ReadMe.txt#L1-L6) | 模板说明 | 说明向导生成的工程结构。 |
| [7–19](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/ReadMe.txt#L7-L19) | 项目文件 | 正确区分项目配置和 IDE 分组文件。 |
| [20–33](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/FakerInput/ReadMe.txt#L20-L33) | 源码索引 | 覆盖入口、设备、队列、跟踪，未列出 util.c 和报告公共头。实际文件清单以工程和版本库为准。 |

#### [LICENSE](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/LICENSE)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–4](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/LICENSE#L1-L4) | 来源 | 根目录保留原作者与版权年份。util.c 另有来源声明，随源码保留。 |
| [5–14](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/LICENSE#L5-L14) | 授权文本 | 文件载明 MIT 许可及原声明保留条件，本次未更动。 |
| [15–21](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/LICENSE#L15-L21) | 结尾 | 免责声明，无程序行为。 |

#### [.gitignore](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore)

| 行号 | 逻辑块 | 审核记录 |
|---|---|---|
| [1–18](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L1-L18) | 本地环境 | 覆盖 IDE 用户文件、Mono 和 Xamarin 产物。 |
| [19–41](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L19-L41) | 编译及 IDE 输出 | 覆盖 Debug、Release、x64、Win32、bin、obj、日志与 .vs。已核验典型 x64 输出。 |
| [42–70](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L42-L70) | 测试与工具输出 | 测试结果、ATL、基准测试、.NET 缓存和生成说明。 |
| [71–99](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L71-L99) | 编译中间产物 | 对象文件、预编译头、调试信息、链接中间文件与构建日志。 |
| [100–125](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L100-L125) | IDE 与跟踪缓存 | 覆盖 C++ 数据库、分析和跟踪文件。未将 Trace.h 源码纳入。 |
| [126–161](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L126-L161) | 分析和覆盖率 | 各测试、代码分析和覆盖率工具生成的目录或文件，保留指定配置例外。 |
| [162–193](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L162-L193) | 打包与发布 | 覆盖若干安装和发布工具的输出，没有对所有可能的驱动发行目录做全局排除。 |
| [194–215](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L194-L215) | 依赖与云工具 | NuGet 包和还原结果，保留 packages 下 build 目录的规则。 |
| [216–230](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L216-L230) | 应用包和缓存 | 应用商店产物与缓存文件，保留以 cache 结尾的目录例外。 |
| [231–249](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L231-L249) | 本地材料 | 第 238 行排除 PFX。SNK 规则被注释。CAT、CER 和任意目录中的 DLL 没有通用排除规则。发布时按文件核对。 |
| [250–282](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L250-L282) | 迁移、数据库及测试生成文件 | 只涉及开发工具输出，未发现与当前跟踪代码重名的生效规则。 |
| [283–313](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L283-L313) | 工具目录 | Node、旧版 IDE、LightSwitch 和 Paket 等模板项，无驱动运行时逻辑。 |
| [314–338](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L314-L338) | 脚本与测试工具 | Python 缓存、测试报告和插件输出。Cake 示例只在注释内。 |
| [339–362](https://github.com/miaminlk/FakerInput/blob/b62507ab9ba23de63207d3e09866b59ed4d826c5/.gitignore#L339-L362) | 其他 IDE 文件 | 结构化构建日志、开发工具设置及历史缓存。当前源码与审核文档没有被命中。 |
