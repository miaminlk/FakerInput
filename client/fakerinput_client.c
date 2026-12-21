#define FAKERINPUT_CLIENT_BUILD
#include "fakerinput_client.h"
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <stdlib.h>
#include "../FakerInput/fakerinputcommon.h"

struct fakerinput_context {
	HANDLE control;
	FakerInputKeyboardReport keyboard;
	UCHAR media[3];
	UCHAR buttons;
};

fakerinput_context *fakerinput_create_context(void) {
	GUID hid_guid;
	HidD_GetHidGuid(&hid_guid);
	HDEVINFO devices = SetupDiGetClassDevsW(&hid_guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (devices == INVALID_HANDLE_VALUE)
	{
		return NULL;
	}

	HANDLE ports[2] = {NULL, NULL};
	DEVINST parent = 0;
	DWORD error = ERROR_DEVICE_NOT_CONNECTED;
	SP_DEVICE_INTERFACE_DATA interface_data = {sizeof(interface_data)};
	for (DWORD index = 0; SetupDiEnumDeviceInterfaces(devices, NULL, &hid_guid, index, &interface_data); ++index)
	{
		SP_DEVINFO_DATA device = {sizeof(device)};
		union {
			SP_DEVICE_INTERFACE_DETAIL_DATA_W detail;
			WCHAR storage[512];
		} path;
		path.detail.cbSize = sizeof(path.detail);
		WCHAR ids[512];
		if (!SetupDiGetDeviceInterfaceDetailW(devices, &interface_data, &path.detail, sizeof(path), NULL, &device)
			|| !SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_HARDWAREID, NULL,
				(PBYTE)ids, sizeof(ids), NULL))
		{
			continue;
		}
		int port;
		if (_wcsicmp(ids, L"HID\\FakerInput&Col05") == 0)
		{
			port = 0;
		}
		else if (_wcsicmp(ids, L"HID\\FakerInput&Col06") == 0)
		{
			port = 1;
		}
		else
		{
			continue;
		}

		DEVINST current;
		if (CM_Get_Parent(&current, device.DevInst, 0) != CR_SUCCESS || (parent && parent != current))
		{
			continue;
		}
		HANDLE handle = CreateFileW(path.detail.DevicePath, GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
		if (handle == INVALID_HANDLE_VALUE)
		{
			error = GetLastError();
			break;
		}
		ports[port] = handle;
		parent = current;
		if (ports[0] && ports[1])
		{
			break;
		}
	}
	SetupDiDestroyDeviceInfoList(devices);
	UCHAR data[CONTROL_REPORT_SIZE] = {REPORTID_API_VERSION_FEATURE_ID};
	DWORD version, written;
	if (!ports[0] || !ports[1])
	{
		goto failed;
	}
	if (!HidD_GetFeature(ports[1], data, sizeof(data)))
	{
		error = GetLastError();
		goto failed;
	}
	memcpy(&version, data + FIELD_OFFSET(FakerInputAPIVersionFeature, ApiVersion), sizeof(version));
	if (version != FAKERINPUT_API_VERSION)
	{
		error = ERROR_REVISION_MISMATCH;
		goto failed;
	}
	data[0] = REPORTID_CHECK_API_VERSION;
	if (!WriteFile(ports[1], data, sizeof(data), &written, NULL))
	{
		error = GetLastError();
		goto failed;
	}
	if (written != sizeof(data))
	{
		error = ERROR_WRITE_FAULT;
		goto failed;
	}

	fakerinput_context *context = calloc(1, sizeof(*context));
	if (!context)
	{
		error = ERROR_NOT_ENOUGH_MEMORY;
		goto failed;
	}
	CloseHandle(ports[1]);
	context->control = ports[0];
	context->keyboard.ReportID = REPORTID_KEYBOARD;
	return context;

failed:
	for (int i = 0; i < 2; ++i)
	{
		if (ports[i])
		{
			CloseHandle(ports[i]);
		}
	}
	SetLastError(error);
	return NULL;
}

uint32_t fakerinput_send(fakerinput_context *context, const fakerinput_event *events, uint32_t count) {
	if (!context || (!events && count))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	for (uint32_t i = 0; i < count; ++i)
	{
		const fakerinput_event *event = &events[i];
		int32_t x = event->x, y = event->y;
		fakerinput_context next = *context;
		UCHAR data[CONTROL_REPORT_SIZE] = {REPORTID_CONTROL};
		FakerInputRelativeMouseReport mouse = {REPORTID_RELATIVE_MOUSE, next.buttons};
		switch (event->type)
		{
		case FAKERINPUT_KEY_DOWN:
		case FAKERINPUT_KEY_UP:
		{
			BOOL press = event->type == FAKERINPUT_KEY_DOWN;
			if (x >= 0xe0 && x <= 0xe7)
			{
				UCHAR bit = (UCHAR)(1u << (x - 0xe0));
				if (press)
				{
					next.keyboard.ShiftKeyFlags |= bit;
				}
				else
				{
					next.keyboard.ShiftKeyFlags &= (UCHAR)~bit;
				}
			}
			else if (x >= 4 && x <= 0x65)
			{
				int slot = -1;
				for (int k = 0; k < KBD_KEY_CODES; ++k)
				{
					if (next.keyboard.KeyCodes[k] == x)
					{
						slot = k;
						break;
					}
					if (press && !next.keyboard.KeyCodes[k] && slot < 0)
					{
						slot = k;
					}
				}
				if (slot >= 0)
				{
					next.keyboard.KeyCodes[slot] = press ? (UCHAR)x : 0;
				}
				else if (press)
				{
					SetLastError(ERROR_BUFFER_OVERFLOW);
					return i;
				}
			}
			else
			{
				goto invalid;
			}
			data[1] = sizeof(next.keyboard);
			memcpy(data + 2, &next.keyboard, data[1]);
			break;
		}
		case FAKERINPUT_MEDIA_DOWN:
		case FAKERINPUT_MEDIA_UP:
		{
			// Bit order follows the consumer collection in Device.c.
			static const int usages[] = {
				0xb5, 0xb6, 0xb7, 0xcd, 0xe2, 0xea, 0xe9, 0xb8,
				0x194, 0x192, 0x221, 0x223, 0x224, 0x225, 0x183, 0x18a,
				0x226, 0x227, 0x22a, 0xb3, 0xb4
			};
			size_t index = 0;
			while (index < ARRAYSIZE(usages) && usages[index] != x)
			{
				++index;
			}
			if (index == ARRAYSIZE(usages))
			{
				goto invalid;
			}
			UCHAR bit = (UCHAR)(1u << (index % 8));
			if (event->type == FAKERINPUT_MEDIA_DOWN)
			{
				next.media[index / 8] |= bit;
			}
			else
			{
				next.media[index / 8] &= (UCHAR)~bit;
			}
			data[1] = sizeof(FakerInputMultimediaReport);
			data[2] = REPORTID_ENHANCED_KEY;
			memcpy(data + 3, next.media, sizeof(next.media));
			break;
		}
		case FAKERINPUT_BUTTON_DOWN:
		case FAKERINPUT_BUTTON_UP:
			if (x < 1 || x > 5)
			{
				goto invalid;
			}
			if (event->type == FAKERINPUT_BUTTON_DOWN)
			{
				next.buttons |= (UCHAR)(1u << (x - 1));
			}
			else
			{
				next.buttons &= (UCHAR)~(1u << (x - 1));
			}
			mouse.Button = next.buttons;
			break;
		case FAKERINPUT_MOVE_RELATIVE:
			if (x < -32767 || x > 32767 || y < -32767 || y > 32767)
			{
				goto invalid;
			}
			mouse.XValue = (SHORT)x;
			mouse.YValue = (SHORT)y;
			break;
		case FAKERINPUT_MOVE_ABSOLUTE:
		case FAKERINPUT_MOVE_NORMALIZED:
		{
			if (event->type == FAKERINPUT_MOVE_ABSOLUTE)
			{
				DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
				if (!dpi)
				{
					return i;
				}
				int64_t dx = (int64_t)x - GetSystemMetrics(SM_XVIRTUALSCREEN);
				int64_t dy = (int64_t)y - GetSystemMetrics(SM_YVIRTUALSCREEN);
				int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
				int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
				SetThreadDpiAwarenessContext(dpi);
				if (dx < 0 || dy < 0 || dx >= width || dy >= height)
				{
					goto invalid;
				}
				// The desktop floors normalized motion. Round up to the first unit in the requested pixel.
				x = (int32_t)((dx * 32768 + width - 1) / width);
				y = (int32_t)((dy * 32768 + height - 1) / height);
			}
			if (x < 0 || x > 32767 || y < 0 || y > 32767)
			{
				goto invalid;
			}
			FakerInputAbsMouseReport absolute = {REPORTID_ABSOLUTE_MOUSE, next.buttons, (USHORT)x, (USHORT)y, 0};
			data[1] = FIELD_OFFSET(FakerInputAbsMouseReport, WheelPosition) + 1;
			memcpy(data + 2, &absolute, data[1]);
			break;
		}
		case FAKERINPUT_SCROLL:
			if (x < -127 || x > 127 || y < -127 || y > 127)
			{
				goto invalid;
			}
			mouse.HWheelPosition = (BYTE)x;
			mouse.WheelPosition = (BYTE)y;
			break;
		default:
invalid:
			SetLastError(ERROR_INVALID_PARAMETER);
			return i;
		}
		if (!data[1])
		{
			data[1] = sizeof(mouse);
			memcpy(data + 2, &mouse, sizeof(mouse));
		}
		DWORD written;
		if (!WriteFile(context->control, data, sizeof(data), &written, NULL))
		{
			return i;
		}
		if (written != sizeof(data))
		{
			SetLastError(ERROR_WRITE_FAULT);
			return i;
		}
		*context = next;
	}
	return count;
}

void fakerinput_destroy_context(fakerinput_context *context) {
	if (context)
	{
		CloseHandle(context->control);
		free(context);
	}
}
