# 0.1.4.1：自编译 UMDF 包、自动松键和双屏定位

本文记录 0.1.4.1 的单写入者实现。当前多连接版本见 [0.1.5.0 状态合并与退出清理](multi-client-0.1.5.md)。

## 安装前提与签名结论

验证对象是本仓库修改后源码生成的 DLL、INF 和 CAT。没有安装官方 FakerInput MSI，也没有用官方二进制替代自编译结果。

0.1.3 新增的 KMDF SYS **仍未取得微软内核签名**；此前的测试签名结果不能证明它能在正常系统中部署。当前构建不使用该 SYS，把两项功能放在 UMDF 中。系统内核组件使用 Windows 自带的 WUDFRd、mshidumdf、HIDCLASS 等，新增代码全部编译为用户态驱动 DLL。

这是架构调整，不是为原 SYS 补上了正式签名，也不是获得微软认证。自用包在安装的测试机内签署 CAT，并将该发布者证书加入该机的 Root 和 TrustedPublisher。测试机正常启动、代码完整性启用，未启用测试签名或内核调试。此结论限于实测 Windows 10 x64 环境；未验证 Secure Boot、HVCI 或 WDAC。

## 实现

| 自编译组件 | 作用 |
|---|---|
| FakerInput.dll | 保留原 HID 协议、键盘、媒体键、相对鼠标；完整包构建时将绝对鼠标顶层集合声明为厂商专用集合 |
| FakerInputUserSession.dll | 仅过滤本设备控制集合 Col05；写入文件对象结束时提交中性报告 |
| FakerInputUserMouse.dll | 仅驱动本设备绝对鼠标集合 Col04；把 HID 报告转换为带虚拟桌面标志的鼠标输入 |

### 异常退出松键

[umdf_session.c](../filter/umdf_session.c) 使用 WDF 文件对象清理回调。第一个成功提交输入的文件对象成为唯一写端；其他写端返回共享冲突，关闭查询句柄不会清除所有者状态。所有者正常关闭或被强杀后，分别释放键盘、媒体键、相对鼠标按钮、绝对鼠标按钮，绝对鼠标保留最后坐标。

协议仍由原 HID 入口验证；只有底层接受的报告才更新持有状态。写入和清理通过 WDF 设备级同步串行执行，不使用超时清键、PID 轮询、后台代理或重试状态。

UMDF 清理时自发的释放请求必须带 HIDCLASS 可识别的文件对象。实现通过 WdfIoTargetOpenLocalTargetByFile 打开下层文件目标，再同步提交释放报告；仅创建无文件上下文的请求不能替代这一步。[微软的文件目标说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfiotarget/ne-wdfiotarget-_wdf_io_target_open_type)

所有者对应文件对象而非 PID。继承或复制的句柄仍存活时不提前松键。网络断开本身不会关闭驱动句柄：调用软件应在会话结束时关闭句柄。本轮没有修改 RustDesk，也没有声称已验证 RustDesk 网络断线集成。

### 双屏绝对坐标

[umdf_mouse.c](../filter/umdf_mouse.c) 从自己的下层 HID 集合读取报告，转换为 MOUSE_INPUT_DATA，再完成 Windows 输入线程的读取请求。绝对坐标使用 MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP；五个按钮转换为按下／松开变化，垂直滚轮转换为有符号 WHEEL_DELTA。挂起读取在设备停止时取消。

报告仍来自自编译 HID 设备；Raw Input 带该设备身份。实现不调用 SendInput、SetCursorPos，也不接管实体鼠标。测试中的 SendInput 只作为 Windows 坐标映射的对照。

完整包构建定义 FAKERINPUT_USER_MOUSE，仅改变绝对鼠标集合的顶层 Usage Page／Usage。微软允许厂商为自己的专用 HID PDO 提供功能驱动，因此没有把这套功能驱动安装到实体鼠标或标准鼠标集合上。未定义此宏时保留原描述符路径；原 vcxproj 默认不定义它。[微软 HID 驱动指导](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/keyboard-and-mouse-hid-client-drivers)

HID 查询也使用下层文件目标，保留 HidD_GetAttributes／GetPreparsedData 等接口。开发中曾实测到普通转发返回无效句柄，不能因为鼠标能移动就忽略这一回归；最终包必须通过既有 check_hid.py。

## 构建与安装

在开发环境执行：

~~~powershell
.\tools\build_umdf.ps1
~~~

脚本使用 Visual C++、Windows SDK 和 WDK，生成三个 DLL、三个 INF 和共享 CAT；只构建，不安装、不创建证书。输出位于开发临时目录 K:\TEM\FakerInput\umdf-build\package。提取版 WDK 可通过 WDKContentRoot 指定。选择 UMDF 2.31 是因为目标 Windows 10 支持到该版本，2.33 要求更新系统。[UMDF 版本表](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/umdf-version-history)

将包和 [sign_install_umdf.ps1](../tools/sign_install_umdf.ps1) 复制到独立测试机，在该机的管理员 PowerShell 中执行脚本。需要可用的 SDK SignTool、WDK DevCon；可用以下环境变量指定实际文件：

~~~powershell
$env:FAKERINPUT_PACKAGE = '包所在目录'
$env:FAKERINPUT_SIGNTOOL = 'signtool.exe 的完整路径'
$env:FAKERINPUT_DEVCON = 'devcon.exe 的完整路径'
.\sign_install_umdf.ps1
~~~

脚本在执行它的机器创建或复用不可导出的本地签名私钥，签署 CAT，导入公开证书，验证六个文件的目录签名，然后安装／更新本设备。不会修改启动签名设置或自动重启。此脚本确实修改目标机证书库和驱动安装状态；本轮只在独立来宾中执行。

安装结束逐一比较三个已安装 DLL 与包内 DLL 的 SHA-256。需要重启时明确输出待重启，不把安装返回码当作功能验收。更改二进制时应同时更新驱动版本；开发中实测过同版本包被复用，DevCon 返回成功但文件仍是旧版。

本脚本用于本轮 UMDF 包的安装／升级，不自动迁移已安装的实验性 0.1.3 KMDF 过滤器。三个组件应成套使用：只编译启用专用鼠标集合的主 DLL 而不安装对应功能驱动，不能获得绝对鼠标输入。

## 验证与边界

测试使用两台独立 Windows 10 x64 build 19045 虚拟机；网络、共享剪贴板、拖放关闭。所有驱动安装、证书导入、按键和显示布局操作都发生在来宾。宿主 RustDesk、输入设备、证书和启动配置未改动。

本轮包构建通过 /W3 /WX，Inf2Cat 无错误或警告。已验证正常安装、旧自编译包升级、实际 DLL 散列及代码完整性状态。完整包的鼠标回归覆盖左右上下边缘和原点、报告长度 7 与旧长度 8；五键和双向垂直滚轮另外核对 Raw Input 和按键状态。

以下是最终 0.1.4.1 包的实测结果，不沿用 0.1.3 SYS 的测试成绩：

| 检查 | 实际结果 |
|---|---|
| 安装及冷启动 | 单 CPU、双 CPU 两台来宾均通过；三个组件设备错误码为 0；冷启动后实际 DLL 与构建包散列一致 |
| 启动完整性 | 两台均返回 CodeIntegrityOptions=1、KernelDebuggerEnabled=false；没有 FakerInput 自定义内核服务 |
| HID 协议 | 两台冷启动后 check_hid.py 的三组既有检查均通过，包含描述符、ABI、报告长度和非法长度拒绝 |
| 关闭与强杀 | 两台各通过 12 组 Ctrl／Alt／Shift／相对按钮／绝对按钮／SetOutputReport 测试；最终样本释放耗时约 4～16 ms，包含测试调度开销，不是延迟承诺 |
| 持续输入中终止 | 两台冷启动后各强杀写端 60 次，无残留 |
| 媒体键、所有权、长按 | 两台均通过实际媒体报告释放、查询句柄隔离、下一写端接管和活跃写端两秒长按 |
| 双 4K 三种布局 | 双 CPU 来宾副屏在右、左、上时各 24 个坐标用例全部通过，共 72 个；五个按钮及正负滚轮亦通过 |
| 冷启动后的鼠标回归 | 双 CPU 来宾双 4K 右侧布局通过；单 CPU 来宾双 1024×768 布局通过；均核对原始设备身份、0x03 标志与实际坐标 |
| 组合键与后续字符 | 双 CPU 来宾冷启动后，Ctrl+V、Alt+Left、Ctrl+C 各 110 次，合计 330 次全部通过；每次随后普通 A 均产生字符 a，无残留修饰键 |

最终实测 DLL 的 SHA-256：

~~~text
FakerInput.dll            C1D33917C2E78E28EEA9E024A8366D403261229979D0CE57CCF88C43DB761AF5
FakerInputUserSession.dll 35D54DD4E30652422F9C5B57CA6F18071585A72ADC1085C5C2FF4F2D7A672466
FakerInputUserMouse.dll   E1A8A69DD172ED77299E973A1170B66841FA70A247C30D6EF2F9A79959F59DE6
~~~

这些散列标识本轮实际加载的构建，不承诺重编译时产生相同 PE 时间戳或相同文件散列。CAT 分别在两台来宾内签署；未把私钥、证书、原始日志、内存现场或机器标识提交到仓库。

复测使用：

~~~powershell
$env:FAKERINPUT_TEST_VM = '1'
python -B tests/check_hid.py
python -B tests/check_session.py
python -B tests/check_desktop.py
~~~

check_desktop 要求两个已经配置好的显示器，脚本自身不修改显示布局。check_session 覆盖正常关闭和强杀、持续写入中终止、查询者隔离和媒体键释放。

早期鼠标原型测试期间曾发生一次虚拟机整机无响应，已保留内存现场；根因未定位，不能归咎于 VirtualBox，也不能用后续功能通过声称已解释该故障。最终包仍限隔离验证，不宣称完成长期稳定性或宿主部署验收。

下层设备已移除或释放写入失败时无法保证送达中性报告；失败记入调试输出，不增加恢复线程或超时状态。多个调用程序需依次取得写入所有权，当前不合并多个写端的键位。

## 回归范围

- FakerInput/Device.c：只给绝对鼠标顶层集合增加构建宏分支；宏关闭时描述符字节不变。
- FakerInput/FakerInput.rc、FakerInput.vcxproj：版本升至 0.1.4.1，用于区分实际安装的自编译包。
- 新增两个 UMDF 模块及各自 INF：显式安装后才改变控制集合的写入所有权／退出释放和绝对鼠标的完整桌面映射。键盘、媒体键、相对鼠标的原报告实现没有改动。
- 新增构建、签署安装脚本：主包构建启用专用集合；安装脚本只操作本包硬件 ID。
- tests/check_desktop.py：保留既有坐标验证，增加五键转换和有符号滚轮回归；check_hid.py、check_session.py 原样复用。
- README、TODO 与历史过滤器文档：更新当前入口，明确旧 SYS 签名仍未完成。

没有修改原 Queue.c、公共协议头、RustDesk 或宿主设备配置。0.1.3 源码保留作历史实验，不被新构建和安装脚本调用。
