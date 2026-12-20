# 0.1.3 可选内核过滤器：句柄清理与虚拟桌面

此页记录历史 KMDF 实验，SYS 的微软内核签名仍未取得。当前自编译包使用 [0.1.4.1 UMDF 实现](umdf-0.1.4.md)，不构建或安装此 SYS。

**两项功能已经实现并在独立 Windows 10 虚拟机通过功能回归，当前仍是实验性组件。** 本轮未安装到宿主机，未改 RustDesk，也未改原 UMDF 实现。新组件需要内核驱动签名；尚未取得供日用系统使用的正式签名。测试中还有一次未定位的整机无响应，详见下文，不能把功能通过表述成生产稳定性验收。

## 机制

新增 [fakerinput_filter.c](../filter/fakerinput_filter.c)，使用 KMDF 的设备过滤器和文件对象生命周期。两个 INF 只匹配 FakerInput 自己的集合，不注册键盘、鼠标或 HID 整个设备类的过滤器。

实现、构建脚本与回归测试见提交 [3e4259b](https://github.com/miaminlk/FakerInput/commit/3e4259b)。

| 路径 | 精确硬件 ID | 行为 |
|---|---|---|
| 控制集合 | HID\\FakerInput&Col05 | 观察 WriteFile／HidD_SetOutputReport 和文件清理 |
| 绝对鼠标 | HID\\FakerInput&Col04 | 在 mouhid 与 mouclass 之间设置虚拟桌面标志 |

鼠标路径采用微软 [moufiltr 示例](https://github.com/microsoft/Windows-driver-samples/tree/main/input/moufiltr) 的连接回调机制。输入仍来自 FakerInput HID 集合，Raw Input 仍带原设备身份。生产代码没有调用 SendInput、SetCursorPos 或安装实体键鼠钩子。

新增 filter 目录按示例的 MS-PL 许可提供，保留 [许可](../filter/LICENSE) 和 [来源声明](../filter/NOTICE)。原 UMDF 的根目录许可保持不变。

### 异常退出自动释放

第一个成功提交输入报告的控制文件对象成为唯一写入者，控制权保持到该文件对象清理。其他文件对象仍可查询，但写入返回 STATUS_SHARING_VIOLATION，Windows 错误码 32。这样结束一个调用者时不会清除另一个调用者正在持有的状态；多个程序需要依次使用设备，当前不实现按应用合并键位。

成功写入后只记录四类报告是否仍有按下状态，以及绝对鼠标最后的坐标。最后一个关联句柄关闭时，框架调用 EvtFileCleanup。它在向下转发 HIDCLASS 的清理请求前，把对应的空键盘、空媒体键、空相对按钮、保留坐标的空绝对按钮报告写入同一个下层文件对象。正常 CloseHandle 和进程被 TerminateProcess 结束都走这条路径。[WDF 文件清理顺序](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfdevice/ns-wdfdevice-_wdf_fileobject_config)

写入和清理使用 KMDF 的设备级同步，在 PASSIVE_LEVEL 顺序执行。没有 PID 轮询、超时清键、额外工作线程、全局锁或常驻代理。协议仍由原 UMDF 入口验证，过滤器只在底层接受后保存状态。

这里的所有者是**文件对象**，不是 PID。DuplicateHandle／继承出去的别名仍存活时，不会提前释放。网络连接中断本身也不等于 CloseHandle，调用软件需要在会话结束时关闭其控制句柄。本轮没有改 RustDesk 的会话管理。

### 双屏绝对定位

只对绝对鼠标集合的 MOUSE_MOVE_ABSOLUTE 包增加 MOUSE_VIRTUAL_DESKTOP，使 Windows 将坐标映射到整个虚拟桌面，Raw Input 标志从 0x01 变为 0x03。相对鼠标集合和物理设备不经过这条路径。[Windows 鼠标坐标标志](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-rawmouse)

调用端仍发送 0～32767 的归一化 X/Y，但基准区域现在是完整虚拟桌面。例如两个横向 4K 屏幕时，(8192,16384) 到达 (1920,1080)，(24576,16384) 到达 (5760,1080)。需要由调用端根据虚拟桌面的起点、宽高归一化像素坐标，负坐标不直接写进无符号 HID 字段。

另有一个实测到的原点问题：即使 Raw Input 已有绝对标志，Windows 对原始 (0,0) 包仍可能不移动指针。过滤回调把这个包的 X 改为一个归一化单位；在本项目两个 4K 显示器的范围内，它仍落在原点像素。此处理无额外状态，已对照验证正、负坐标布局。没有承诺宽度超过 65536 像素的桌面精度。

## 构建和安装边界

原 UMDF 包使用 0.1.2，本次配套 SYS／INF／资源版本为 0.1.3.0。不装过滤器时，原有执行路径和原有限制都保留。

在 Windows 开发环境运行：

```powershell
.\tools\build_filter.ps1
```

脚本使用已安装的 Visual C++、SDK 和 WDK，在 K:\TEM\FakerInput\filter-build 生成未签名的 SYS、两个 INF 和 CAT，不安装驱动。提取版 WDK 可通过 WDKContentRoot 环境变量指定。KMDF 明确选 1.31，因为目标是 Windows 10 2004 及以后；1.33 要求 Windows 11／Server 2022，不能为追求最新而破坏目标系统支持。[KMDF 版本表](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/kmdf-version-history)

隔离虚拟机中，先安装本分叉的 UMDF 包，再对两个精确硬件 ID 更新对应 INF。构建目录本身不是可直接用于正式系统的发行包。测试为 SYS 和 CAT 签署来宾内临时证书，并在该来宾启用测试签名，重启后核对服务、设备状态和实际文件。

**安装实测没有省略签名门槛。** 只信任私有证书、未启用测试签名时，鼠标过滤设备出现 Code 52。启用来宾测试签名后才正常加载。内核调试保持关闭；当前没有微软正式签名，也未验证 Secure Boot／HVCI。正式部署应完成适用的微软驱动签名流程，不能把 UMDF 私有签名安装成功当作 KMDF 也可直接安装的证据。[内核驱动签名政策](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-)

## 实测

新建独立虚拟机，Windows 10 x64 build 19045，网络、共享剪贴板和拖放关闭。安装、测试证书、启动配置、Driver Verifier 和键鼠注入均仅发生在来宾。测试使用标准 HID 客户端，没有经过 RustDesk 或 AHK。

| 检查 | 结果 |
|---|---|
| 构建 | 仓库内 build_filter.ps1 实跑通过；MSVC 14.51，SDK/WDK 10.0.26100.0，/W3 /WX；Inf2Cat 零错误、零警告 |
| 安装及冷启动 | 两个过滤设备和其余四个 HID 集合状态均为 OK；FakerInputFilter 服务运行；实际 SYS 与签名测试包散列相同，CAT 覆盖校验通过 |
| 句柄关闭与强杀 | Ctrl、Alt、Shift、相对按钮、绝对按钮、HidD_SetOutputReport 六种路径各测正常关闭和强杀，共 12 例。单 CPU 与双 CPU 的 Driver Verifier 环境均通过 |
| 持续输入中终止 | 持续交替发送 Ctrl 按下／松开时随机终止子进程，单 CPU 与双 CPU 环境各 60 次，均无残留 |
| 媒体键 | 从媒体集合实际 ReadFile 读到按下报告 02 40 00 00；强杀写端后收到 02 00 00 00，连续三轮通过 |
| 所有者隔离 | 另开句柄的写入得到错误 32；关闭它不清除原写入者按键；原写入者退出后新写入者可立即成功 |
| 长按 | 活跃写入者持续持有 Ctrl 两秒，未被自动清除 |
| 原有组合键 | Ctrl+V、Alt+Left、Ctrl+C 各 110 次通过，随后普通 A 生成字符 a，没有粘连 |
| 两个 4K 屏幕 | 单 CPU 下，副屏在右、左、上三种布局各 24 例，共 72 例全部通过。双 CPU 下再测右侧布局 24 例通过 |
| 定位依据 | 同时核对 FakerInput 原始设备事件、0x03 标志和实际 GetCursorPos。用相同原始坐标的 Windows 虚拟桌面输入作对照，包含原点、边缘、负 X／Y 和旧绝对报告长度 8 |
| Driver Verifier | 仅检查 FakerInputFilter.sys，标准标志 0x001209bb；单／双 CPU 回归均在其启用期间执行，未收到 Verifier 违规或生成新的蓝屏小转储 |
| 协议回归 | 0.1.2 的 check_hid.py 三组检查继续通过 |

双 CPU 最后一组普通退出／强杀测试从开始结束子进程到观察到释放，测得约 13～52 ms。它包含测试进程调度和采样开销，不是延迟保证。

测试包中已签名 SYS 的 SHA-256 为：

```text
3EF245A08FF84EEE8AA45AF16EC15C5FACB09144F09618AC2E98EAC43E5B70F1
```

该散列只标识这次实际加载的文件。编译时间和测试签名会影响文件散列，不是可复现构建或正式发布证明。

### 已保留的未定位故障

早期双 CPU 测试在切换双 4K 布局后发生过一次整机无响应，串口、Guest Control 和来宾心跳都失效，已保存内存现场并重启该独立测试机。后来单 CPU 验证、恢复双 CPU后的冷启动及功能回归均通过，但没有定位这次无响应的根因。

未安装任何 FakerInput 的第二台对照机也出现过串口执行通道不响应，**但其 Guest Control 仍可用**；这不是同一组完整症状，不能据此证明前者由 VirtualBox 引起。对照机还发生过显示模式设置返回不支持，未完成同等双 4K 整机故障复现。

因此当前版本仅作实验验证，尚不能用于替换日用系统版本。没有为了掩盖此现象加入重试、监控重启或定时清键。

## 重复测试

只在可丢弃的 Windows 虚拟机中执行。check_session 会创建并终止自己的写入子进程，check_desktop 会移动指针；桌面测试需要两个已配置好的显示器。脚本不会安装驱动、修改启动签名设置或设置显示布局。

```powershell
$env:FAKERINPUT_TEST_VM = '1'
python -B tests/check_hid.py
python -B tests/check_session.py
python -B tests/check_desktop.py
```

## 回归范围与限制

新增的运行时仅在 filter/fakerinput_filter.c。既有 UMDF 的 Queue.c、Device.c、公共协议头和工程文件均未改动。只有显式安装新 INF 后，控制集合的写入所有权／清理和绝对鼠标的映射行为才改变。既有文件的修改限于 README、历史报告入口和 TODO 状态。

底层设备已经移除、底层写入失败或内核资源耗尽时，不承诺还能提交释放报告；失败会记入驱动调试输出。本次没有加入失败重试状态。没有实现多个写入者同时合并键位，也没有把调用软件的网络会话接入设备句柄管理。
