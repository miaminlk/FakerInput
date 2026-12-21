"""Exercise the public DLL in an isolated interactive Windows guest."""
import ctypes as c
import ctypes.wintypes as w
import os
from pathlib import Path
import subprocess
import sys
from time import monotonic, sleep

if sys.platform != 'win32' or os.getenv('FAKERINPUT_TEST_VM') != '1':
	sys.exit('Run only in an isolated Windows VM with FAKERINPUT_TEST_VM=1.')

class event(c.Structure):
	_fields_ = [('type', c.c_uint32), ('x', c.c_int32), ('y', c.c_int32)]

path = Path(os.getenv('FAKERINPUT_CLIENT_DLL',
	Path(os.environ['ProgramFiles']) / 'FakerInput Local/current/client/FakerInputClient.dll'))
client = c.WinDLL(str(path), use_last_error=True)
client.fakerinput_create_context.restype = c.c_void_p
client.fakerinput_create_context.argtypes = []
client.fakerinput_send.argtypes = [c.c_void_p, c.POINTER(event), c.c_uint32]
client.fakerinput_send.restype = c.c_uint32
client.fakerinput_destroy_context.argtypes = [c.c_void_p]
client.fakerinput_destroy_context.restype = None
user = c.WinDLL('user32')
user.GetAsyncKeyState.restype = c.c_short
mode = sys.argv[1] if len(sys.argv) > 1 else 'all'
ctx = client.fakerinput_create_context()
if mode == 'missing':
	assert not ctx and c.get_last_error() == 1167, (ctx, c.get_last_error())
	print('PASS: no connection without the device')
	sys.exit(0)
assert ctx, c.get_last_error()

def send(context, *items):
	events = (event * len(items))(*(event(*item) for item in items))
	sent = client.fakerinput_send(context, events, len(events))
	assert sent == len(events), (items, sent, c.get_last_error())

def expect(*pressed):
	deadline = monotonic() + 1
	while True:
		held = {vk for vk in (0xa2, 0xa3, 0xa4, 0xa0, 0x41, 0x42, 0x56, 1, 2, 4, 5, 6)
			if user.GetAsyncKeyState(vk) & 0x8000}
		if held == set(pressed):
			return
		assert monotonic() < deadline, (held, pressed)
		sleep(.002)

def point():
	p = w.POINT()
	assert user.GetCursorPos(c.byref(p))
	return p.x, p.y

if mode == 'child':
	send(ctx, (1, 0xe0), (1, 4), (3, 1))
	print('ready', flush=True)
	sys.stdin.readline()
	client.fakerinput_destroy_context(ctx)
	sys.exit(0)

expect()
for how in ('close', 'kill'):
	child = subprocess.Popen([sys.executable, '-B', __file__, 'child'],
		stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
	try:
		assert child.stdout.readline().strip() == 'ready'
		expect(0xa2, 0x41, 1)
		send(ctx, (1, 0xe0), (1, 5), (3, 1))
		expect(0xa2, 0x41, 0x42, 1)
		if how == 'close':
			child.stdin.close()
		else:
			child.kill()
		assert (child.wait(timeout=5) == 0) == (how == 'close')
		expect(0xa2, 0x42, 1)
		send(ctx, (4, 1), (2, 5), (2, 0xe0))
		expect()
	finally:
		if child.poll() is None:
			child.kill()
			child.wait()
print('PASS: two processes share Ctrl and a button across normal and forced exit')

events = (event * 3)(event(1, 0xe4), event(1, 0x66), event(1, 4))
assert client.fakerinput_send(ctx, events, 3) == 1 and c.get_last_error() == 87
expect(0xa3)
send(ctx, (2, 0xe4))
expect()
send(ctx, (1, 4), (1, 5), (1, 4))
expect(0x41, 0x42)
send(ctx, (2, 4), (1, 5))
expect(0x42)
send(ctx, (2, 5))
expect()
send(ctx, *((1, key) for key in range(4, 10)))
assert client.fakerinput_send(ctx, c.byref(event(1, 10)), 1) == 0 and c.get_last_error() == 111
send(ctx, *((2, key) for key in range(4, 10)))
expect()
other = client.fakerinput_create_context()
assert other, c.get_last_error()
send(other, *((1, key) for key in range(4, 10)))
assert client.fakerinput_send(ctx, c.byref(event(1, 0x19)), 1) == 0
client.fakerinput_destroy_context(other)
send(ctx, (1, 0xe1))
expect(0xa0)
send(ctx, (2, 0xe1))
expect()
print('PASS: partial batches, six-key limit and failed driver writes preserve client state')

user.SetThreadDpiAwarenessContext.restype = c.c_void_p
user.SetThreadDpiAwarenessContext(c.c_void_p(-4))
left, top, width, height = [user.GetSystemMetrics(i) for i in (76, 77, 78, 79)]
for x, y in [(left, top), (left + width - 1, top + height - 1),
	(left + width // 4, top + height // 4), (left + width * 3 // 4, top + height * 3 // 4), (400, 350)]:
	send(ctx, (6, x, y))
	sleep(.07)
	assert point() == (x, y), (point(), x, y)
send(ctx, (3, 1), (6, 480, 330), (5, 15, -8))
sleep(.08)
expect(1)
assert point() != (480, 330)
send(ctx, (4, 1), (10, 16384, 16384))
sleep(.07)
expect()
assert point() == (left + width // 2, top + height // 2), point()
for item in [(3, 6), (5, -32768, 0), (6, left - 1, top), (7, 0, 128), (10, 32768, 0), (99, 0)]:
	assert client.fakerinput_send(ctx, c.byref(event(*item)), 1) == 0 and c.get_last_error() == 87
print('PASS: virtual desktop pixel coordinates, normalized motion, hold and drag', left, top, width, height)

user.CreateWindowExW.restype = w.HWND
hwnd = user.CreateWindowExW(8, 'STATIC', 'FakerInput client test', 0x90c00101,
	10, 10, 720, 550, None, None, None, None)
assert hwnd
user.SetForegroundWindow(w.HWND(hwnd))
send(ctx, (6, 380, 360), (3, 1), (4, 1))
sleep(.08)
send(ctx, (7, -1, 1))
msg = w.MSG()
wheels = {}
deadline = monotonic() + 1
while monotonic() < deadline and len(wheels) < 2:
	while user.PeekMessageW(c.byref(msg), None, 0, 0, 1):
		if msg.message in (0x20a, 0x20e):
			wheels[msg.message] = c.c_short(msg.wParam >> 16).value
		user.TranslateMessage(c.byref(msg))
		user.DispatchMessageW(c.byref(msg))
	sleep(.002)
assert wheels == {0x20a: 120, 0x20e: -120}, wheels
user.DestroyWindow(w.HWND(hwnd))
send(ctx, (8, 0xb5), (9, 0xb5))
send(ctx, (1, 0xe2), (1, 4), (3, 1))
expect(0xa4, 0x41, 1)
client.fakerinput_destroy_context(ctx)
expect()
print('PASS: horizontal/vertical wheel messages, media write and held input on close')
