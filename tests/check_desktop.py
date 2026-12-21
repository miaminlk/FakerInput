import os, sys, ctypes as c, ctypes.wintypes as w, struct, json, uuid
from time import sleep, perf_counter
if sys.platform != "win32" or os.environ.get("FAKERINPUT_TEST_VM") != "1":
	sys.exit("Run only in an isolated Windows VM with FAKERINPUT_TEST_VM=1.")
u = c.WinDLL('user32', use_last_error=True)
k = c.WinDLL('kernel32', use_last_error=True)
hid = c.WinDLL('hid', use_last_error=True)
cm = c.WinDLL('cfgmgr32')
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
u.GetForegroundWindow.restype = u.CreateWindowExW.restype = k.CreateFileW.restype = w.HANDLE
k.CreateFileW.argtypes = [w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE]
u.GetAsyncKeyState.restype = u.GetKeyState.restype = c.c_short
k.CloseHandle.argtypes = [w.HANDLE]
u.SetForegroundWindow.argtypes = u.DestroyWindow.argtypes = [w.HWND]
ctl = None
ports = {}
def emit(h, data):
	buffer=data.ljust(65,b'\0')
	n=w.DWORD()
	if not k.WriteFile(w.HANDLE(h),buffer,len(buffer),c.byref(n),None):
		raise c.WinError(c.get_last_error())
def point():
	p=w.POINT()
	assert u.GetCursorPos(c.byref(p))
	return [p.x,p.y]
keynames={0xa2:'Ctrl',0xa3:'RCtrl',0xa4:'Alt',0xa5:'RAlt',0xa0:'Shift',0xa1:'RShift',0x56:'V',0x25:'Left',0x41:'A',1:'LButton'}
screens=[]
@c.WINFUNCTYPE(w.BOOL,w.HANDLE,w.HDC,c.POINTER(w.RECT),w.LPARAM)
def display(h,dc,rect,param):
	r=rect.contents
	screens.append([r.left,r.top,r.right-r.left,r.bottom-r.top])
	return True
assert u.EnumDisplayMonitors(None,None,display,0)
dims=[u.GetSystemMetrics(i) for i in (76,77,78,79)]

assert len(screens)==2, screens
ime=c.WinDLL('imm32')
ime.ImmDisableIME(0)
hwnd=u.CreateWindowExW(8,'STATIC','FakerInput isolated test target (test guest)',0x90c00101,10,10,screens[0][2]-20,screens[0][3]-90,None,None,None,None)
assert hwnd
ime.ImmAssociateContext(w.HWND(hwnd),None)
u.SetForegroundWindow(hwnd)
sleep(.1)
if u.GetForegroundWindow()!=hwnd:
	u.WindowFromPoint.argtypes=[w.POINT]
	u.WindowFromPoint.restype=w.HWND
	assert not any(u.GetAsyncKeyState(code)&0x8000 for code in keynames)
	u.SetCursorPos(450,350)
	sleep(.05)
	assert u.WindowFromPoint(w.POINT(450,350))==hwnd, (hwnd, u.WindowFromPoint(w.POINT(450,350)),u.GetForegroundWindow())
	u.mouse_event(2,0,0,0,0)
	u.mouse_event(4,0,0,0,0)
raw_records=[]
seen={0:"no-device"}
u.GetRawInputData.argtypes=[w.HANDLE,w.UINT,c.c_void_p,c.POINTER(w.UINT),w.UINT]
u.GetRawInputDeviceInfoW.argtypes=[w.HANDLE,w.UINT,c.c_void_p,c.POINTER(w.UINT)]
def pump(delay):
	deadline=perf_counter()+delay
	msg=w.MSG()
	while True:
		while u.PeekMessageW(c.byref(msg),None,0,0,1):
			if msg.message==0xff and msg.hWnd==hwnd:
				b=c.create_string_buffer(128)
				size=w.UINT(len(b))
				assert u.GetRawInputData(msg.lParam,0x10000003,b,c.byref(size),24)==48
				device=struct.unpack_from('<Q',b,8)[0]
				if device not in seen:
					path=c.create_unicode_buffer(512)
					n=w.UINT(512)
					assert u.GetRawInputDeviceInfoW(device,0x20000007,path,c.byref(n))>=0
					code=path.value.upper().split('#')[1]
					seen[device]=code
				flags,buttons,wheel,x,y=struct.unpack_from('<H2xHH4xii',b,24)
				raw_records.append([seen[device],flags,x,y,buttons,wheel])
			u.TranslateMessage(c.byref(msg))
			u.DispatchMessageW(c.byref(msg))
		if perf_counter()>=deadline:
			break
		sleep(.001)
	assert u.GetForegroundWindow()==hwnd,"focus lost"
def win_move(x,y,virtual):
	b=c.create_string_buffer(struct.pack('<I4xiiIII4xQ',0,x,y,0,0x8001|(0x4000 if virtual else 0),0,0),40)
	assert u.SendInput(1,b,40)==1
pump(.25)
rid=c.create_string_buffer(struct.pack('<HHIQ',1,2,0,hwnd),16)
assert u.RegisterRawInputDevices(rid,1,16)
guid = (c.c_byte*16).from_buffer_copy(uuid.UUID('4d1e55b2-f16f-11cf-88cb-001111000030').bytes_le)
n = w.ULONG()
assert cm.CM_Get_Device_Interface_List_SizeW(c.byref(n),guid,None,0) == 0
buf = c.create_unicode_buffer(n.value)
assert cm.CM_Get_Device_Interface_ListW(guid,None,buf,n.value,0) == 0
for path in buf[:].split('\0'):
	if "hid#system&col0" not in path.lower() and "vid_fe0f&pid_00ff" not in path.lower():
		continue
	h = k.CreateFileW(path,0xc0000000,3,None,3,0,None)
	if h == c.c_void_p(-1).value:
		continue
	attr=(w.USHORT*6)(12)
	if not hid.HidD_GetAttributes(w.HANDLE(h),attr) or (attr[2],attr[3])!=(0xfe0f,0xff):
		k.CloseHandle(h)
		continue
	pre = c.c_void_p()
	assert hid.HidD_GetPreparsedData(w.HANDLE(h),c.byref(pre))
	caps = (w.USHORT*64)()
	assert hid.HidP_GetCaps(pre,caps)==0x110000
	hid.HidD_FreePreparsedData(pre)
	if caps[1]==0xff00 and caps[0] in (1,2):
		ports[caps[0]]=h
	else:
		k.CloseHandle(h)
assert sorted(ports)==[1,2], list(ports)
ctl=ports[1]
emit(ports[2],struct.pack('<B3xI',0x41,1))
print(json.dumps(dict(os=sys.getwindowsversion().build,screens=screens,dims=dims)),flush=True)
assert not any(u.GetAsyncKeyState(code)&0x8000 for code in keynames)
def initial_position():
	assert u.SetCursorPos(850,700)
	pump(.025)
	assert point()==[850,700]
	raw_records.clear()
for ax,ay in [(8192,16384),(24576,16384),(16384,8192),(16384,24576),(32767,32767),(32767,0),(0,32767),(1,1),(0,0),(16384,16384),(8192,16384),(24576,16384)]:
	for length in [7,8]:
		initial_position()
		emit(ctl,struct.pack('<BBBBHHB',0x40,length,4,0,ax,ay,0))
		pump(.09)
		f=point()
		samples=list(raw_records)
		motion=[a for a in samples if 'COL04' in a[0]]
		assert len(motion)==1, (motion,samples,ax,ay,length)
		_,flags,x,y,buttons,wheel=motion[0]
		positions=[]
		controls=[]
		for virtual in [False,True]:
			initial_position()
			win_move(x,y,virtual)
			pump(.09)
			positions.append(point())
			controls.append(raw_records[:])
		assert flags == 3 and f == positions[1], (ax,ay,length,flags,f,positions)
		print(json.dumps(dict(hid=[ax,ay],length=length,raw=samples,faker=f,win_primary=positions[0],win_virtual=positions[1],pr=controls[0],vr=controls[1])),flush=True)
ax=(450-dims[0])*32767//dims[2]
ay=(350-dims[1])*32767//dims[3]
for bit,vk in enumerate([1,2,4,5,6]):
	for pressed in [True,False]:
		raw_records.clear()
		emit(ctl,struct.pack('<BBBBHHB',0x40,7,4,(1<<bit) if pressed else 0,ax,ay,0))
		pump(.05)
		motion=[r for r in raw_records if 'COL04' in r[0]]
		assert len(motion)==1 and motion[0][4]==(1<<(bit*2+(0 if pressed else 1))),motion
		assert bool(u.GetAsyncKeyState(vk)&0x8000)==pressed,(vk,pressed)
for wheel in [-1,1]:
	raw_records.clear()
	emit(ctl,struct.pack('<BBBBHHb',0x40,7,4,0,ax,ay,wheel))
	pump(.05)
	motion=[r for r in raw_records if 'COL04' in r[0]]
	assert len(motion)==1 and motion[0][4:]==[0x400,(wheel*120)&0xffff],motion
initial_position()
emit(ctl,struct.pack('<BBBBhhbb',64,8,3,0,17,-9,-1,1))
pump(.09)
motion=[r for r in raw_records if 'COL04' in r[0]]
assert len(motion)==2 and motion[0][1:]==[0,17,-9,0x400,(-120)&0xffff],motion
assert motion[1][1:]==[0,0,0,0x800,120],motion
assert point()!=[850,700],'relative motion did not move the pointer'
print('PASS: virtual desktop coordinates, five buttons, relative motion and both wheels')
emit(ctl,struct.pack('<BBBBHHBx',0x40,8,4,0,16384,16384,0))
pump(.08)
for h in ports.values():
	k.CloseHandle(h)
ports.clear()
ctl=None
u.DestroyWindow(w.HWND(hwnd))
