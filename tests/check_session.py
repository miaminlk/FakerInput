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
keynames={0xa2:'Ctrl',0xa3:'RCtrl',0xa4:'Alt',0xa5:'RAlt',0xa0:'Shift',0xa1:'RShift',0x56:'V',0x25:'Left',0x41:'A',0x42:'B',0x43:'C',0x44:'D',0x45:'E',0x46:'F',0x47:'G',1:'LButton',2:'RButton',4:'MButton'}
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
		elif cmd.startswith('packet '):
			emit(ctl,bytes.fromhex(cmd[7:]))
		elif cmd.startswith('output '):
			buf=c.create_string_buffer(bytes.fromhex(cmd[7:]).ljust(65,b'\0'),65)
			assert hid.HidD_SetOutputReport(w.HANDLE(ctl),buf,65),c.get_last_error()
		elif cmd.startswith('repeat '):
			packet=bytes.fromhex(cmd[7:])
			print(cmd,flush=True)
			while True:
				emit(ctl,packet)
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

def send_child(process, command):
	process.stdin.write(command+'\n');process.stdin.flush()
	assert process.stdout.readline().strip()==command

def wait_keys(expected):
	deadline=perf_counter()+1
	while set(down())!=set(expected) and perf_counter()<deadline:
		sleep(.002)
	assert set(down())==set(expected),(expected,down())

assert not down(), down()
writers=[]
for usage in (4,5):
	p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
	assert p.stdout.readline().strip()=='ready'
	writers.append(p)
	send_child(p,'repeat '+bytes((64,9,1,1,0,usage)).hex())
wait_keys(['Ctrl','A','B'])
sleep(.2)
assert all(p.poll() is None for p in writers),'concurrent writer failed'
writers[0].kill();writers[0].wait(timeout=5)
wait_keys(['Ctrl','B'])
assert writers[1].poll() is None,'remaining writer stopped'
writers[1].kill();writers[1].wait(timeout=5)
wait_keys([])
print('PASS: simultaneous writers and cleanup preserve the remaining input',flush=True)
if mode=='parallel':
	sys.exit(0)

for name,expected in [('ctrl','Ctrl'),('alt','Alt'),('shift','Shift'),('relative','LButton'),('absolute','LButton'),('output','Ctrl')]:
	for how in ('close','kill'):
		u.SetCursorPos(500,350)
		p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
		assert p.stdout.readline().strip()=='ready'
		p.stdin.write(name+'\n');p.stdin.flush()
		assert p.stdout.readline().strip()==name
		sleep(.1)
		assert down()==[expected], (name,down())
		# A neutral report from another connection must preserve the held input.
		connect()
		num=w.DWORD()
		ok=k.WriteFile(w.HANDLE(ctl),bytes((64,9,1))+bytes(62),65,c.byref(num),None)
		err=c.get_last_error()
		assert ok and num.value==65, (name,ok,err,num.value)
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

for first_report,second_report in [(1,1),(3,3),(4,4),(3,4),(4,3)]:
	for how in ('close','kill'):
		writers=[]
		for index in range(2):
			p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
			assert p.stdout.readline().strip()=='ready'
			writers.append(p)
		packets=[]
		for index,report in enumerate((first_report,second_report)):
			if report==1:
				packet=bytes((64,9,1,1 if index==0 else 3,0,4,6 if index==0 else 5))
			elif report==3:
				packet=bytes((64,8,3,3 if index==0 else 5))
			else:
				packet=struct.pack('<BBBBHHB',64,7,4,3 if index==0 else 5,8192,16384,0)
			packets.append(packet)
		first=['Ctrl','A','C'] if first_report==1 else ['LButton','RButton']
		second=['Ctrl','Shift','A','B'] if second_report==1 else ['LButton','MButton']
		both=set(first+second)
		send_child(writers[0],'packet '+packets[0].hex())
		wait_keys(first)
		send_child(writers[1],'output '+packets[1].hex())
		wait_keys(both)
		neutral=bytes((64,9,1)) if first_report==1 else bytes((64,8,3))
		send_child(writers[0],'packet '+neutral.hex())
		wait_keys(second)
		send_child(writers[0],'packet '+packets[0].hex())
		wait_keys(both)
		point=w.POINT();assert u.GetCursorPos(c.byref(point))
		if how=='kill':
			writers[0].kill()
		else:
			writers[0].stdin.write('close\n');writers[0].stdin.flush()
		writers[0].wait(timeout=5)
		wait_keys(second)
		after=w.POINT();assert u.GetCursorPos(c.byref(after))
		assert (after.x,after.y)==(point.x,point.y),'closing a connection moved the pointer'
		send_child(writers[1],'packet '+neutral.hex())
		wait_keys([])
		send_child(writers[1],'output '+packets[1].hex())
		wait_keys(second)
		writers[1].stdin.write('close\n');writers[1].stdin.flush()
		assert writers[1].wait(timeout=5)==0
		wait_keys([])
		print(json.dumps(dict(multiple_reports=[first_report,second_report],exit=how,other_connection='preserved')),flush=True)

connect()
first_ports=ports.copy()
ports={}
connect()
emit(first_ports[1],bytes((64,9,1,1,0,4)))
key(1,5)
wait_keys(['Ctrl','A','B'])
for handle in first_ports.values():
	assert k.CloseHandle(handle)
wait_keys(['Ctrl','B'])
close();wait_keys([])
print('PASS: two connections in one process keep independent keys',flush=True)

connect()
key(1,4)
p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
assert p.stdout.readline().strip()=='ready'
send_child(p,'packet '+bytes((64,9,1,2,0,5,6,7,8,9)).hex())
expected=['Ctrl','Shift','A','B','C','D','E','F']
wait_keys(expected)
for bad in [bytes((64,9,1,1,0,4,10)),bytes((64,8,1))]:
	num=w.DWORD()
	assert not k.WriteFile(w.HANDLE(ctl),bad.ljust(65,b'\0'),65,c.byref(num),None)
	wait_keys(expected)
key()
wait_keys(['Shift','B','C','D','E','F'])
p.kill();p.wait(timeout=5)
wait_keys([])
close()
print('PASS: failed writes preserve other connections and the six-key state',flush=True)

connect()
key(4,4)
wait_keys(['Alt','A'])
for index in range(60):
	p=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
	assert p.stdout.readline().strip()=='ready'
	p.stdin.write('storm\n');p.stdin.flush()
	assert p.stdout.readline().strip()=='storm'
	sleep(.01+(index%7)*.003)
	p.kill();p.wait(timeout=5)
	wait_keys(['Alt','A'])
key();wait_keys([]);close()
print('PASS: 60 terminations while another connection holds Alt+A',flush=True)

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
	q=subprocess.Popen([sys.executable,'-B','-u',__file__,'writer'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
	assert q.stdout.readline().strip()=='ready'
	for step in range(4):
		if step==0:
			send_child(p,'media')
		elif step==1:
			send_child(q,'output '+bytes((64,4,2,96)).hex())
		elif step==2:
			p.kill();p.wait(timeout=5)
		else:
			q.stdin.write('close\n');q.stdin.flush()
			assert q.wait(timeout=5)==0
		ov=overlapped();ov.event=k.CreateEventW(None,True,False,None)
		buf=c.create_string_buffer(4);num=w.DWORD()
		ok=k.ReadFile(w.HANDLE(h),buf,4,c.byref(num),c.byref(ov))
		if not ok:
			assert c.get_last_error()==997,c.get_last_error()
			assert k.WaitForSingleObject(ov.event,1000)==0,'media report missing'
			assert k.GetOverlappedResult(w.HANDLE(h),c.byref(ov),c.byref(num),False)
		k.CloseHandle(ov.event)
		assert num.value==4
		assert buf.raw==bytes((2,[64,96,96,0][step],0,0)),list(buf.raw)
k.CloseHandle(h)
print('PASS: shared media keys survive one connection exiting',flush=True)
