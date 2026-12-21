# FakerInputClient for Windows x64

本包包含三个自编译 UMDF 驱动组件、客户端 DLL、C 头文件、导入库和 C、AHK 示例。用户程序加载 `FakerInputClient.dll`，安装工具负责驱动。目标机使用 Windows 10 x64、管理员权限和系统自带的 Windows PowerShell 5.1，无需 SDK、WDK 或 Python。

## 安装和维护

完整解压到本地目录。在该目录的管理员命令提示符或管理员 PowerShell 中运行对应入口。

| 文件 | 行为 |
|---|---|
| `install.cmd` | 首次安装或升级。升级前保存上一个版本。重复安装同一份包保留回退点。 |
| `status.cmd` | 核对当前设备、驱动文件、签名和客户端，显示是否有可回退版本。 |
| `rollback.cmd` | 恢复上一个版本。首次安装没有旧版本时使用卸载。 |
| `uninstall.cmd` | 删除本工具管理的设备、驱动包、客户端、回退副本和对应证书。 |

在维护前，请先让使用此客户端的程序退出。升级时三个驱动要一起更换。回退保存一层，升级前只有分叉的旧驱动时，回退也恢复为只有旧驱动的状态。保留解压后的工具以便维护。

工具在目标机本地创建代码签名证书，为 CAT 签名并将公钥证书加入本机 Root 和 TrustedPublisher。签署后删除新产生的私钥。升级前已有的发布者证书不归本工具管理。工具不更改启动签名设置，不自动重启。SHA256.json 用于核对包内文件，不提供外部发布者认证。

## 创建连接、发送和关闭

安装后可从 `%ProgramFiles%\FakerInput Local\current\client` 加载 DLL，也可以把解压包的 `client\FakerInputClient.dll` 放在自己的程序旁边。C/C++ 项目包含 `fakerinput_client.h` 并链接 `FakerInputClient.lib`。完整示例见 `client/ctrl_v.c`。

```c
#include <windows.h>
#include "fakerinput_client.h"

int paste(void) {
	fakerinput_context *context = fakerinput_create_context();
	if (!context)
	{
		return (int)GetLastError();
	}
	const fakerinput_event events[] = {
		{FAKERINPUT_KEY_DOWN, 0xe0, 0},
		{FAKERINPUT_KEY_DOWN, 0x19, 0},
		{FAKERINPUT_KEY_UP,   0x19, 0},
		{FAKERINPUT_KEY_UP,   0xe0, 0}
	};
	uint32_t sent = fakerinput_send(context, events, ARRAYSIZE(events));
	int error = sent == ARRAYSIZE(events) ? 0 : (int)GetLastError();
	fakerinput_destroy_context(context);
	return error;
}
```

在实际的长连接软件中，打开会话时创建一次 context，按需多次调用 send，断开时销毁。一个 context 的所有调用由调用方串行执行。不同 context 可由不同项目或进程同时使用。关闭后指针失效。进程异常退出会触发驱动按连接清理。远程网络断开时，仍需由接入的软件主动关闭对应连接。

每次调用按数组顺序逐个提交，返回成功的事件数。返回数小于请求数时，立即读取 `GetLastError()`，下标等于返回数的事件失败，后续事件尚未发送。已成功的事件不会自动撤销。连接继续使用时可显式松开已按下的键，也可关闭连接清理自身状态。不同连接之间的输入可以交错。

## AHK 调用

`client/ctrl_v.ahk` 可直接用 64 位 AHK_Z 2.1 运行。示例将 Ctrl+V 发送到当前前台窗口，读取的剪贴板内容由目标程序决定。示例从脚本所在目录加载客户端，按住 Ctrl、按下和松开 V、松开 Ctrl，最后销毁连接。合入自己的常驻脚本时，把加载和创建连接放在初始化阶段，退出时先销毁连接，再释放 DLL。

## 供其他语言使用的 ABI

函数使用 Windows x64 C ABI。context 是指针。事件固定 12 字节，依次为无符号 32 位 type、有符号 32 位 x 和 y。不使用的字段填 0。发送接口最后一个参数是事件数量，返回值为无符号 32 位整数。

| type | 事件 | x | y |
|---|---|---|---|
| 1 / 2 | 键盘按下 / 松开 | HID 键盘页用法编号 0x04 至 0x65 或 0xe0 至 0xe7 | 0 |
| 3 / 4 | 鼠标按钮按下 / 松开 | 1 左、2 右、3 中、4 X1、5 X2 | 0 |
| 5 | 相对移动 | X 位移，−32767 至 32767 | Y 位移，同范围 |
| 6 | 绝对移动 | 虚拟桌面的物理像素 X | 物理像素 Y，可为负数 |
| 7 | 滚轮 | 水平格数，−127 至 127 | 垂直格数，同范围 |
| 8 / 9 | 媒体键按下 / 松开 | HID 消费者页用法编号，例如 0xcd 播放暂停、0xe2 静音 | 0 |
| 10 | 归一化绝对移动 | 0 至 32767 | 0 至 32767 |

键盘使用 HID 键位编号。A 至 Z 对应 0x04 至 0x1d，Enter 为 0x28，左 Ctrl 为 0xe0，左 Alt 为 0xe2，左方向键为 0x50。字符结果受当前键盘布局和输入法影响。合并后最多同时按住六个不同的普通键，另有八个修饰键。滚轮按格计，一格为 120 Windows 滚轮单位。

物理像素路径按当前虚拟桌面边界换算，副屏在主屏左侧或上方时可传负坐标。在非交互桌面或调用方已有归一化数据时，可直接传 type 10。该接口不依赖后台转发服务。

## Python 调用示例

```python
import ctypes as c
import os
from pathlib import Path

dll = c.WinDLL(str(Path(os.environ['ProgramFiles']) / 'FakerInput Local/current/client/FakerInputClient.dll'), use_last_error=True)
class event(c.Structure):
	_fields_ = [('type', c.c_uint32), ('x', c.c_int32), ('y', c.c_int32)]

dll.fakerinput_create_context.restype = c.c_void_p
dll.fakerinput_send.argtypes = [c.c_void_p, c.POINTER(event), c.c_uint32]
dll.fakerinput_send.restype = c.c_uint32
dll.fakerinput_destroy_context.argtypes = [c.c_void_p]
dll.fakerinput_destroy_context.restype = None
context = dll.fakerinput_create_context()
if not context:
	raise c.WinError(c.get_last_error())
try:
	events = (event * 2)(event(5, 20, 0), event(5, -20, 0))
	if dll.fakerinput_send(context, events, len(events)) != len(events):
		raise c.WinError(c.get_last_error())
finally:
	dll.fakerinput_destroy_context(context)
```
