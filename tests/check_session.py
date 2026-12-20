import os, sys, ctypes as c, ctypes.wintypes as w, struct, json, subprocess, uuid
from time import sleep, perf_counter
if sys.platform != "win32" or os.environ.get("FAKERINPUT_TEST_VM") != "1":
	sys.exit("Run only in an isolated Windows VM with FAKERINPUT_TEST_VM=1.")
u = c.WinDLL('user32', use_last_error=True)
k = c.WinDLL('kernel32', use_last_error=True)
hid = c.WinDLL('hid', use_last_error=True)
cm = c.WinDLL('cfgmgr32')
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
k.CreateFileW.restype = w.HANDLE
k.CreateFileW.argtypes = [w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE]
u.GetAsyncKeyState.restype = u.GetKeyState.restype = c.c_short
k.CloseHandle.argtypes = [w.HANDLE]
ctl = None
ports = {}
def connect():
	global ctl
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
def emit(h, data):
	buffer=data.ljust(65,b'\0')
	n=w.DWORD()
	if not k.WriteFile(w.HANDLE(h),buffer,len(buffer),c.byref(n),None):
		raise c.WinError(c.get_last_error())
def key(mod=0, usage=0):
	emit(ctl,bytes((0x40,9,1,mod,0,usage)))
def close():
	global ctl
	for h in ports.values():
		k.CloseHandle(h)
	ports.clear()
	ctl=None
keynames={0xa2:'Ctrl',0xa3:'RCtrl',0xa4:'Alt',0xa5:'RAlt',0xa0:'Shift',0xa1:'RShift',0x56:'V',0x25:'Left',0x41:'A',1:'LButton'}
def down():
	return [s for code,s in keynames.items() if u.GetAsyncKeyState(code)&0x8000]
dims=[u.GetSystemMetrics(i) for i in (76,77,78,79)]
mode=sys.argv[1] if len(sys.argv)>1 else 'test'

if mode == 'writer':
	connect()
	print('ready', flush=True)
	for line in sys.stdin:
		cmd=line.strip()
		if cmd == 'ctrl':
			key(1)
		elif cmd == 'alt':
			key(4)
		elif cmd == 'shift':
			key(2)
		elif cmd == 'relative':
			emit(ctl,bytes((64,8,3,1)))
		elif cmd == 'absolute':
			x=int((500-dims[0])*32767/dims[2])
			y=int((350-dims[1])*32767/dims[3])
			emit(ctl,struct.pack('<BBBBHHBx',0x40,8,4,1,x,y,0))
		elif cmd == 'output':
			buf=c.create_string_buffer(bytes((64,9,1,1))+bytes(61),65)
			assert hid.HidD_SetOutputReport(w.HANDLE(ctl),buf,65), c.get_last_error()
		elif cmd == 'media':
			emit(ctl,bytes((64,4,2,64)))
		elif cmd == 'storm':
			print(cmd,flush=True)
			while True:
				key(1);key()
		elif cmd == 'close':
			close()
			sys.exit(0)
		else:
			raise ValueError(cmd)
		print(cmd,flush=True)
	sys.exit(0)
assert not down(), down()
for name,expected in [('ctrl','Ctrl'),('alt','Alt'),('shift','Shift'),('relative','LButton'),('absolute','LButton'),('output','Ctrl')]:
	for how in ('close','kill'):
		u.SetCursorPos(500,350)
		p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
		assert p.stdout.readline().strip()=='ready'
		p.stdin.write(name+'\n');p.stdin.flush()
		assert p.stdout.readline().strip()==name
		sleep(.1)
		assert down()==[expected], (name,down())
		# Unrelated handles must neither release the owner nor take it over.
		connect()
		num=w.DWORD()
		ok=k.WriteFile(w.HANDLE(ctl),bytes((64,9,1))+bytes(62),65,c.byref(num),None)
		err=c.get_last_error()
		assert not ok and err==32, (name,ok,err)
		close()
		sleep(.1)
		assert down()==[expected], (name,'other handle closed',down())
		if name=='ctrl' and how=='kill':
			sleep(2)
			assert down()==[expected], 'held key expired'
		start=perf_counter()
		if how=='kill':
			p.kill()
		else:
			p.stdin.write('close\n');p.stdin.flush()
		rc=p.wait(timeout=5)
		assert (rc!=0)==(how=='kill'),rc
		while down() and perf_counter()-start<1:
			sleep(.002)
		elapsed=round((perf_counter()-start)*1000)
		assert not down(), (name,how,down())
		connect()
		key(0,4);key()
		sleep(.05)
		assert not down()
		close()
		print(json.dumps(dict(input=name,exit=how,released_ms=elapsed,ownership='isolated',next_writer='ok')),flush=True)

for index in range(60):
	p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
	assert p.stdout.readline().strip()=='ready'
	p.stdin.write('storm\n');p.stdin.flush()
	assert p.stdout.readline().strip()=='storm'
	sleep(.01+(index%7)*.003)
	p.kill();p.wait(timeout=5)
	deadline=perf_counter()+1
	while down() and perf_counter()<deadline:
		sleep(.002)
	assert not down(), (index,down())
print('PASS: 60 terminations during continuous input',flush=True)

guid=(c.c_byte*16).from_buffer_copy(uuid.UUID('4d1e55b2-f16f-11cf-88cb-001111000030').bytes_le)
n=w.ULONG()
assert cm.CM_Get_Device_Interface_List_SizeW(c.byref(n),guid,None,0)==0
names=c.create_unicode_buffer(n.value)
assert cm.CM_Get_Device_Interface_ListW(guid,None,names,n.value,0)==0
path=next(p for p in names[:].split('\0') if 'system&col02' in p.lower())
h=k.CreateFileW(path,0x80000000,3,None,3,0x40000000,None)
assert h!=c.c_void_p(-1).value,c.get_last_error()
class overlapped(c.Structure):
	_fields_=[('internal',c.c_size_t),('internal_high',c.c_size_t),('offset',w.DWORD),('offset_high',w.DWORD),('event',w.HANDLE)]
k.CreateEventW.restype=w.HANDLE
k.WaitForSingleObject.argtypes=[w.HANDLE,w.DWORD]
for index in range(3):
	p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
	assert p.stdout.readline().strip()=='ready'
	p.stdin.write('media\n');p.stdin.flush()
	assert p.stdout.readline().strip()=='media'
	for step in range(2):
		ov=overlapped();ov.event=k.CreateEventW(None,True,False,None)
		buf=c.create_string_buffer(4);num=w.DWORD()
		ok=k.ReadFile(w.HANDLE(h),buf,4,c.byref(num),c.byref(ov))
		if not ok:
			assert c.get_last_error()==997,c.get_last_error()
			assert k.WaitForSingleObject(ov.event,1000)==0,'media report missing'
			assert k.GetOverlappedResult(w.HANDLE(h),c.byref(ov),c.byref(num),False)
		k.CloseHandle(ov.event)
		assert num.value==4
		assert buf.raw==bytes((2,64 if step==0 else 0,0,0)),list(buf.raw)
		if step==0:
			p.kill();p.wait(timeout=5)
k.CloseHandle(h)
print('PASS: media reports are released after termination',flush=True)
