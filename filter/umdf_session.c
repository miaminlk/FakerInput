#include <windows.h>
#include <stdio.h>
#include <wdf.h>
#include <hidclass.h>
typedef struct session_state {
	WDFFILEOBJECT owner;
	WDFIOTARGET target;
	UCHAR release_reports[4][65];
	BOOLEAN held[4];
} session_state;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(session_state, get_state)
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD add_device;
EVT_WDF_DEVICE_PREPARE_HARDWARE prepare_hardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE release_hardware;
EVT_WDF_IO_QUEUE_IO_WRITE write_report;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL control_report;
EVT_WDF_FILE_CLEANUP cleanup_file;
VOID write_report(WDFQUEUE queue, WDFREQUEST request, size_t length) {
	WDFDEVICE device = WdfIoQueueGetDevice(queue);
	session_state *state = get_state(device);
	WDFFILEOBJECT file = WdfRequestGetFileObject(request);
	WDF_REQUEST_SEND_OPTIONS options;
	PUCHAR packet;
	NTSTATUS status;
	UNREFERENCED_PARAMETER(length);
	if (!file || (state->owner && state->owner != file))
	{
		WdfRequestComplete(request, STATUS_SHARING_VIOLATION);
		return;
	}
	status = WdfRequestRetrieveInputBuffer(request, 65, (PVOID *)&packet, NULL);
	if (!NT_SUCCESS(status))
	{
		WdfRequestComplete(request, status);
		return;
	}
	// The HID minidriver validates the protocol before the accepted state is saved.
	WdfRequestFormatRequestUsingCurrentType(request);
	WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SYNCHRONOUS);
	WdfRequestSend(request, WdfDeviceGetIoTarget(device), &options);
	status = WdfRequestGetStatus(request);
	if (NT_SUCCESS(status) && packet[0] == 64 && packet[2] >= 1 && packet[2] <= 4)
	{
		ULONG index = packet[2] - 1;
		state->owner = file;
		state->held[index] = FALSE;
		switch (packet[2])
		{
		case 1:
			state->held[index] = packet[3] != 0;
			for (ULONG i = 5; i < 11; ++i)
			{
				state->held[index] |= packet[i] != 0;
			}
			break;
		case 2:
			state->held[index] = (packet[3] | packet[4] | packet[5]) != 0;
			break;
		case 3:
			state->held[index] = (packet[3] & 31) != 0;
			break;
		case 4:
			state->held[index] = (packet[3] & 31) != 0;
			RtlCopyMemory(&state->release_reports[index][4], &packet[4], 4);
			break;
		}
	}
	WdfRequestComplete(request, status);
}

VOID control_report(WDFQUEUE queue, WDFREQUEST request, size_t output_size,
	size_t input_size, ULONG code) {
	WDF_REQUEST_SEND_OPTIONS options;
	UNREFERENCED_PARAMETER(output_size);
	if (code == IOCTL_HID_SET_OUTPUT_REPORT)
	{
		write_report(queue, request, input_size);
		return;
	}
	WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
	if (!WdfRequestSend(request, WdfDeviceGetIoTarget(WdfIoQueueGetDevice(queue)), &options))
	{
		WdfRequestComplete(request, WdfRequestGetStatus(request));
	}
}


VOID cleanup_file(WDFFILEOBJECT file) {
	WDFDEVICE device = WdfFileObjectGetDevice(file);
	session_state *state = get_state(device);
	if (state->owner != file)
	{
		return;
	}
	for (ULONG index = 0; index < 4; ++index)
	{
		if (state->held[index])
		{
			WDF_MEMORY_DESCRIPTOR buffer;
			WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&buffer, state->release_reports[index], 65);
			NTSTATUS status = WdfIoTargetSendWriteSynchronously(
				state->target, NULL, &buffer, NULL, NULL, NULL);
			if (!NT_SUCCESS(status))
			{
				char message[96];
				_snprintf_s(message, sizeof(message), _TRUNCATE,
					"FakerInput cleanup report %lu failed: %08lx\n", index + 1, status);
				OutputDebugStringA(message);
			}
			state->held[index] = FALSE;
		}
	}
	state->owner = NULL;
}

NTSTATUS prepare_hardware(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated) {
	WDF_IO_TARGET_OPEN_PARAMS parameters;
	UNREFERENCED_PARAMETER(raw);
	UNREFERENCED_PARAMETER(translated);
	// HIDCLASS requires a file object even for driver-created release writes.
	WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_FILE(&parameters, NULL);
	return WdfIoTargetOpen(get_state(device)->target, &parameters);
}

NTSTATUS release_hardware(WDFDEVICE device, WDFCMRESLIST resources) {
	UNREFERENCED_PARAMETER(resources);
	WdfIoTargetClose(get_state(device)->target);
	return STATUS_SUCCESS;
}

NTSTATUS add_device(WDFDRIVER driver, PWDFDEVICE_INIT init) {
	WDFDEVICE device;
	WDF_OBJECT_ATTRIBUTES attributes;
	WDF_FILEOBJECT_CONFIG files;
	WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
	WDF_IO_QUEUE_CONFIG queue;
	UNREFERENCED_PARAMETER(driver);

	WdfFdoInitSetFilter(init);
	WDF_FILEOBJECT_CONFIG_INIT(&files, WDF_NO_EVENT_CALLBACK,
		WDF_NO_EVENT_CALLBACK, cleanup_file);
	files.FileObjectClass = WdfFileObjectWdfCannotUseFsContexts;
	WdfDeviceInitSetFileObjectConfig(init, &files, WDF_NO_OBJECT_ATTRIBUTES);
	WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
	callbacks.EvtDevicePrepareHardware = prepare_hardware;
	callbacks.EvtDeviceReleaseHardware = release_hardware;
	WdfDeviceInitSetPnpPowerEventCallbacks(init, &callbacks);
	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, session_state);
	attributes.SynchronizationScope = WdfSynchronizationScopeDevice;
	attributes.ExecutionLevel = WdfExecutionLevelPassive;
	NTSTATUS status = WdfDeviceCreate(&init, &attributes, &device);
	if (!NT_SUCCESS(status))
	{
		return status;
	}

	WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
	attributes.ParentObject = device;
	session_state *state = get_state(device);
	status = WdfIoTargetCreate(device, &attributes, &state->target);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	static const UCHAR sizes[] = {9, 4, 8, 7};
	for (ULONG i = 0; i < 4; ++i)
	{
		state->release_reports[i][0] = 64;
		state->release_reports[i][1] = sizes[i];
		state->release_reports[i][2] = (UCHAR)(i + 1);
	}
	WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchParallel);
	queue.EvtIoWrite = write_report;
	queue.EvtIoDeviceControl = control_report;
	return WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry) {
	WDF_DRIVER_CONFIG config;
	WDF_DRIVER_CONFIG_INIT(&config, add_device);
	return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
