"""Run only in a disposable Windows VM with FAKERINPUT_TEST_VM=1."""
import ctypes as c
from ctypes import wintypes as w
import os
import struct
import sys
import uuid

if sys.platform != "win32" or os.environ.get("FAKERINPUT_TEST_VM") != "1":
	sys.exit("Run in an isolated Windows test VM with FAKERINPUT_TEST_VM=1.")

k = c.WinDLL("kernel32", use_last_error=True)
hid = c.WinDLL("hid", use_last_error=True)
cm = c.WinDLL("cfgmgr32")
k.CreateFileW.restype = w.HANDLE
k.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
k.CloseHandle.argtypes = [w.HANDLE]
guid = (c.c_byte * 16).from_buffer_copy(uuid.UUID("4d1e55b2-f16f-11cf-88cb-001111000030").bytes_le)
size = w.ULONG()
assert cm.CM_Get_Device_Interface_List_SizeW(c.byref(size), guid, None, 0) == 0
names = c.create_unicode_buffer(size.value)
assert cm.CM_Get_Device_Interface_ListW(guid, None, names, size.value, 0) == 0
ports = {}
values = []
lengths = {}
for path in filter(None, names[:].split("\0")):
	h = k.CreateFileW(path, 0, 3, None, 3, 0, None)
	if h == c.c_void_p(-1).value:
		continue
	attr = (w.USHORT * 6)(12)
	if not hid.HidD_GetAttributes(w.HANDLE(h), attr) or (attr[2], attr[3]) != (0xfe0f, 0xff):
		k.CloseHandle(h)
		continue
	pd = c.c_void_p()
	assert hid.HidD_GetPreparsedData(w.HANDLE(h), c.byref(pd))
	caps = (w.USHORT * 32)()
	assert hid.HidP_GetCaps(pd, caps) == 0x110000
	lengths[(caps[1], caps[0])] = tuple(caps[2:5])
	for kind in range(3):
		count = w.USHORT(caps[[24, 27, 30][kind]])
		if not count.value:
			continue
		buffer = c.create_string_buffer(72 * count.value)
		assert hid.HidP_GetValueCaps(kind, buffer, c.byref(count), pd) == 0x110000
		for index in range(count.value):
			record = buffer.raw[index * 72:(index + 1) * 72]
			report_id = record[2]
			usage = struct.unpack_from("<H", record, 56)[0]
			exponent, unit, minimum, maximum = struct.unpack_from("<IIii", record, 32)
			values.append((report_id, usage, minimum, maximum, unit, exponent))
	hid.HidD_FreePreparsedData(pd)
	k.CloseHandle(h)
	if caps[1] == 0xff00 and caps[0] in (1, 2):
		ports[caps[0]] = k.CreateFileW(path, 0xc0000000, 3, None, 3, 0, None)
		assert ports[caps[0]] != c.c_void_p(-1).value
assert sorted(ports) == [1, 2], "Expected FakerInput control and version collections"

# HID capabilities must expose the public range and preserve only XY's units.
assert sorted(v[2:] for v in values if v[0] == 3 and v[1] in (48, 49)) == [
	(-32767, 32767, 0, 0), (-32767, 32767, 0, 0)]
assert sorted(v[4:] for v in values if v[0] == 4 and v[1] in (48, 49)) == [(17, 15), (17, 15)]
unitless = [v for v in values if (v[0] == 4 and v[1] == 56) or v[0] in (64, 65, 66)]
assert len(unitless) == 5 and all(v[4:] == (0, 0) for v in unitless)
assert lengths[(1, 6)][:2] == (9, 2)
assert lengths[(0xff00, 1)][:2] == (65, 65)
if (0xff00, 3) in lengths:
	assert lengths[(0xff00, 3)][0] == 9, 'Expected the shared relative/absolute mouse report'
print("PASS: descriptor ranges, units and report lengths")

# Keep the version ABI at offset four; unsupported queries must not consume reads.
for seed in (0x35, 0xa5):
	buffer = c.create_string_buffer(bytes([66]) + bytes([seed]) * 64, 65)
	assert hid.HidD_GetFeature(w.HANDLE(ports[2]), buffer, 65), c.get_last_error()
	assert buffer.raw[:8] == struct.pack("<B3xI", 66, 1)
buffer = c.create_string_buffer(bytes([64]) + bytes(64), 65)
transferred = w.DWORD()
assert not k.DeviceIoControl(w.HANDLE(ports[1]), 0x000b01a2, None, 0, buffer, 65, c.byref(transferred), None)
assert c.get_last_error() == 50, "GET_INPUT_REPORT must return ERROR_NOT_SUPPORTED"
print("PASS: feature ABI and explicit unsupported input query")

def write_packet(port, data, expected, fill=0):
	packet = data.ljust(65, bytes([fill]))
	transferred = w.DWORD()
	ok = k.WriteFile(w.HANDLE(port), packet, len(packet), c.byref(transferred), None)
	assert bool(ok) == expected, (data[:3].hex(), c.get_last_error())
	if expected:
		assert transferred.value == 65, transferred.value

write_packet(ports[2], struct.pack("<B3xI", 65, 1), True)
for report_id, length, payload in [
	(1, 9, bytes(8)), (2, 4, bytes(3)), (3, 8, bytes(7)),
	(4, 7, struct.pack("<BHHB", 0, 16384, 16384, 0)),
	(4, 8, struct.pack("<BHHBx", 0, 16384, 16384, 0)),
]:
	for fill in (0, 0x5a):
		write_packet(ports[1], bytes([64, length, report_id]) + payload, True, fill)
for length, report_id in [(0, 1), (8, 1), (9, 3), (63, 4), (9, 127)]:
	write_packet(ports[1], bytes([64, length, report_id]), False)
write_packet(ports[1], bytes([64, 9, 1]) + bytes(8), True)
print("PASS: four report types, legacy absolute padding, full writes and invalid lengths")
for h in ports.values():
	k.CloseHandle(h)
