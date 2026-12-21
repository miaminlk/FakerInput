#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <stdio.h>

// The caller supplies a local directory containing the signed three-INF package.
int wmain(int argc, wchar_t **argv) {
	if (argc != 3)
	{
		return ERROR_INVALID_PARAMETER;
	}
	static const struct {
		const wchar_t *name;
		const wchar_t *id;
	} devices[] = {
		{L"FakerInput", L"root\\FakerInput"},
		{L"FakerInputUserSession", L"HID\\FakerInput&Col05"},
		{L"FakerInputUserMouse", L"HID\\FakerInput&Col04"}
	};
	BOOL restart = FALSE;
	for (size_t i = 0; i < ARRAYSIZE(devices); ++i)
	{
		WCHAR inf[MAX_PATH];
		if (swprintf_s(inf, ARRAYSIZE(inf), L"%s\\%s.inf", argv[2], devices[i].name) < 0)
		{
			return ERROR_FILENAME_EXCED_RANGE;
		}
		if (i == 0 && wcscmp(argv[1], L"create") == 0)
		{
			GUID class_id;
			WCHAR class_name[MAX_CLASS_NAME_LEN];
			if (!SetupDiGetINFClassW(inf, &class_id, class_name, ARRAYSIZE(class_name), NULL))
			{
				return (int)GetLastError();
			}
			HDEVINFO list = SetupDiCreateDeviceInfoList(&class_id, NULL);
			if (list == INVALID_HANDLE_VALUE)
			{
				return (int)GetLastError();
			}
			SP_DEVINFO_DATA device = {sizeof(device)};
			WCHAR ids[] = L"root\\FakerInput\0";
			BOOL ok = SetupDiCreateDeviceInfoW(list, class_name, &class_id, NULL, NULL,
					DICD_GENERATE_ID, &device)
				&& SetupDiSetDeviceRegistryPropertyW(list, &device, SPDRP_HARDWAREID, (PBYTE)ids, sizeof(ids))
				&& SetupDiCallClassInstaller(DIF_REGISTERDEVICE, list, &device);
			DWORD error = GetLastError();
			SetupDiDestroyDeviceInfoList(list);
			if (!ok)
			{
				return (int)error;
			}
		}
		BOOL reboot = FALSE;
		if (!UpdateDriverForPlugAndPlayDevicesW(NULL, devices[i].id, inf,
			INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &reboot))
		{
			DWORD error = GetLastError();
			fwprintf(stderr, L"Failed to bind %s (0x%08lx)\n", devices[i].id, error);
			return (int)error;
		}
		restart |= reboot;
	}
	return restart ? ERROR_SUCCESS_REBOOT_REQUIRED : ERROR_SUCCESS;
}
