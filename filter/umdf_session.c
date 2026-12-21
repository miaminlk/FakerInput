#include <windows.h>
#include <stdio.h>
#include <wdf.h>
#include <hidclass.h>
typedef struct session_state {
	WDFIOTARGET target;
	LIST_ENTRY connections;
} session_state;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(session_state, get_state)
typedef struct connection_state {
	LIST_ENTRY entry;
	UCHAR modifiers;
	UCHAR keys[6];
	UCHAR media[3];
	UCHAR buttons;
} connection_state;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(connection_state, get_connection)
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD add_device;
EVT_WDF_DEVICE_PREPARE_HARDWARE prepare_hardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE release_hardware;
EVT_WDF_IO_QUEUE_IO_WRITE write_report;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL control_report;
EVT_WDF_FILE_CLEANUP cleanup_file;
NTSTATUS send_report(WDFDEVICE device, WDFFILEOBJECT file, WDFREQUEST request, PUCHAR packet) {
	session_state *state = get_state(device);
	connection_state *connection = file ? get_connection(file) : NULL;
	BOOLEAN input_report = packet[0] == 64 && packet[2] >= 1 && packet[2] <= 4;
	UCHAR original[8], merged[8];
	NTSTATUS status;
	if (request && !file)
	{
		return STATUS_INVALID_HANDLE;
	}
	if (input_report)
	{
		UCHAR keys[256] = {0};
		RtlCopyMemory(original, &packet[3], sizeof(original));
		RtlCopyMemory(merged, original, sizeof(merged));
		if (packet[2] == 1)
		{
			for (ULONG i = 2; i < 8; ++i)
			{
				keys[original[i]] = 1;
			}
		}
		else if (packet[2] >= 3)
		{
			merged[0] &= 31;
		}
		for (PLIST_ENTRY entry = state->connections.Flink;
			entry != &state->connections; entry = entry->Flink)
		{
			connection_state *other = CONTAINING_RECORD(entry, connection_state, entry);
			if (other == connection)
			{
				continue;
			}
			switch (packet[2])
			{
			case 1:
				merged[0] |= other->modifiers;
				for (ULONG i = 0; i < 6; ++i)
				{
					keys[other->keys[i]] = 1;
				}
				break;
			case 2:
				for (ULONG i = 0; i < 3; ++i)
				{
					merged[i] |= other->media[i];
				}
				break;
			default:
				merged[0] |= other->buttons;
				break;
			}
		}
		if (packet[2] == 1)
		{
			ULONG count = 0;
			RtlZeroMemory(&merged[2], 6);
			for (ULONG key = 1; key < 256; ++key)
			{
				if (keys[key])
				{
					if (count == 6)
					{
						return STATUS_BUFFER_OVERFLOW;
					}
					merged[2 + count++] = (UCHAR)key;
				}
			}
		}
		RtlCopyMemory(&packet[3], merged, sizeof(merged));
	}
	// Preserve the original header for validation by the HID minidriver.
	if (request)
	{
		WDF_REQUEST_SEND_OPTIONS options;
		WdfRequestFormatRequestUsingCurrentType(request);
		WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SYNCHRONOUS);
		WdfRequestSend(request, WdfDeviceGetIoTarget(device), &options);
		status = WdfRequestGetStatus(request);
	}
	else
	{
		WDF_MEMORY_DESCRIPTOR buffer;
		WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&buffer, packet, 65);
		status = WdfIoTargetSendWriteSynchronously(state->target, NULL, &buffer, NULL, NULL, NULL);
	}
	if (input_report)
	{
		RtlCopyMemory(&packet[3], original, sizeof(original));
		if (NT_SUCCESS(status) && connection)
		{
			switch (packet[2])
			{
			case 1:
				connection->modifiers = original[0];
				RtlCopyMemory(connection->keys, &original[2], 6);
				break;
			case 2:
				RtlCopyMemory(connection->media, original, 3);
				break;
			default:
				connection->buttons = original[0] & 31;
				break;
			}
			if (!connection->entry.Flink)
			{
				InsertTailList(&state->connections, &connection->entry);
			}
		}
	}
	return status;
}

VOID write_report(WDFQUEUE queue, WDFREQUEST request, size_t length) {
	PUCHAR packet;
	UNREFERENCED_PARAMETER(length);
	NTSTATUS status = WdfRequestRetrieveInputBuffer(request, 65, (PVOID *)&packet, NULL);
	if (NT_SUCCESS(status))
	{
		status = send_report(WdfIoQueueGetDevice(queue), WdfRequestGetFileObject(request), request, packet);
	}
	WdfRequestComplete(request, status);
}

VOID control_report(WDFQUEUE queue, WDFREQUEST request, size_t output_size,
	size_t input_size, ULONG code) {
	WDF_REQUEST_SEND_OPTIONS options;
	UNREFERENCED_PARAMETER(output_size);
	UNREFERENCED_PARAMETER(input_size);
	if (code == IOCTL_HID_SET_OUTPUT_REPORT)
	{
		PUCHAR packet;
		NTSTATUS status = WdfRequestRetrieveInputBuffer(request, 65, (PVOID *)&packet, NULL);
		if (NT_SUCCESS(status))
		{
			status = send_report(WdfIoQueueGetDevice(queue), WdfRequestGetFileObject(request), request, packet);
		}
		WdfRequestComplete(request, status);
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
	connection_state *connection = get_connection(file);
	if (!connection->entry.Flink)
	{
		return;
	}
	RemoveEntryList(&connection->entry);
	BOOLEAN held[] = {
		connection->modifiers != 0,
		(connection->media[0] | connection->media[1] | connection->media[2]) != 0,
		connection->buttons != 0
	};
	for (ULONG i = 0; i < 6; ++i)
	{
		held[0] |= connection->keys[i] != 0;
	}
	static const UCHAR sizes[] = {9, 4, 8};
	for (ULONG index = 0; index < 3; ++index)
	{
		if (held[index])
		{
			UCHAR packet[65] = {64, sizes[index], (UCHAR)(index + 1)};
			NTSTATUS status = send_report(device, NULL, NULL, packet);
			if (!NT_SUCCESS(status))
			{
				char message[96];
				_snprintf_s(message, sizeof(message), _TRUNCATE,
					"FakerInput cleanup report %lu failed: %08lx\n", index + 1, status);
				OutputDebugStringA(message);
			}
		}
	}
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
	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, connection_state);
	WdfDeviceInitSetFileObjectConfig(init, &files, &attributes);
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
	InitializeListHead(&state->connections);
	status = WdfIoTargetCreate(device, &attributes, &state->target);
	if (!NT_SUCCESS(status))
	{
		return status;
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
