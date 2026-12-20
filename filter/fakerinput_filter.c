#include <ntddk.h>
#include <wdf.h>
#include <ntddmou.h>
#include <kbdmou.h>
#include <hidclass.h>

typedef struct device_state {
	CONNECT_DATA mouse_connection;
	WDFFILEOBJECT owner;
	UCHAR release_reports[4][65];
	BOOLEAN held[4];
} device_state;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(device_state, get_state)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD add_device;
EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL mouse_control;
EVT_WDF_IO_QUEUE_IO_WRITE write_report;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL control_report;
EVT_WDF_FILE_CLEANUP cleanup_file;

VOID mouse_packets(PDEVICE_OBJECT device, PMOUSE_INPUT_DATA start,
	PMOUSE_INPUT_DATA end, PULONG consumed) {
	device_state *state = get_state(WdfWdmDeviceGetWdfDeviceHandle(device));
	for (PMOUSE_INPUT_DATA packet = start; packet != end; ++packet)
	{
		if (packet->Flags & MOUSE_MOVE_ABSOLUTE)
		{
			packet->Flags |= MOUSE_VIRTUAL_DESKTOP;
			// Windows skips an all-zero mouse movement; one normalized unit
			// still maps to the first pixel on this desktop.
			if (!packet->LastX && !packet->LastY)
			{
				packet->LastX = 1;
			}
		}
	}
	((PSERVICE_CALLBACK_ROUTINE)state->mouse_connection.ClassService)(
		state->mouse_connection.ClassDeviceObject, start, end, consumed);
}

VOID mouse_control(WDFQUEUE queue, WDFREQUEST request, size_t output_size,
	size_t input_size, ULONG code) {
	WDFDEVICE device = WdfIoQueueGetDevice(queue);
	device_state *state = get_state(device);
	WDF_REQUEST_SEND_OPTIONS options;
	NTSTATUS status;
	UNREFERENCED_PARAMETER(output_size);
	UNREFERENCED_PARAMETER(input_size);
	if (code == IOCTL_INTERNAL_MOUSE_CONNECT)
	{
		PCONNECT_DATA connection;
		if (state->mouse_connection.ClassService)
		{
			WdfRequestComplete(request, STATUS_SHARING_VIOLATION);
			return;
		}
		status = WdfRequestRetrieveInputBuffer(request, sizeof(*connection),
			(PVOID *)&connection, NULL);
		if (!NT_SUCCESS(status))
		{
			WdfRequestComplete(request, status);
			return;
		}
		state->mouse_connection = *connection;
		connection->ClassDeviceObject = WdfDeviceWdmGetDeviceObject(device);
		connection->ClassService = mouse_packets;
	}
	WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
	if (!WdfRequestSend(request, WdfDeviceGetIoTarget(device), &options))
	{
		WdfRequestComplete(request, WdfRequestGetStatus(request));
	}
}

VOID write_report(WDFQUEUE queue, WDFREQUEST request, size_t length) {
	WDFDEVICE device = WdfIoQueueGetDevice(queue);
	device_state *state = get_state(device);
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
	device_state *state = get_state(device);
	if (state->owner != file)
	{
		return;
	}
	// Cleanup precedes HIDCLASS cleanup; its file object is still usable below us.
	for (ULONG index = 0; index < 4; ++index)
	{
		if (state->held[index])
		{
			KEVENT event;
			IO_STATUS_BLOCK result;
			PDEVICE_OBJECT lower = WdfDeviceWdmGetAttachedDevice(device);
			KeInitializeEvent(&event, NotificationEvent, FALSE);
			PIRP irp = IoBuildSynchronousFsdRequest(IRP_MJ_WRITE, lower,
				state->release_reports[index], 65, NULL, &event, &result);
			if (irp)
			{
				IoGetNextIrpStackLocation(irp)->FileObject = WdfFileObjectWdmGetFileObject(file);
				NTSTATUS status = IoCallDriver(lower, irp);
				if (status == STATUS_PENDING)
				{
					KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
					status = result.Status;
				}
				if (!NT_SUCCESS(status))
				{
					DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
						"FakerInput cleanup report %lu status %08x\n", index + 1, status);
				}
			}
			else
			{
				DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
					"FakerInput cleanup allocation failed\n");
			}
			state->held[index] = FALSE;
		}
	}
	state->owner = NULL;
}

NTSTATUS add_device(WDFDRIVER driver, PWDFDEVICE_INIT init) {
	WCHAR hardware_ids[256];
	ULONG bytes;
	NTSTATUS status;
	BOOLEAN control = FALSE, mouse = FALSE;
	WDF_OBJECT_ATTRIBUTES attributes;
	WDF_IO_QUEUE_CONFIG queue;
	WDFDEVICE device;
	UNREFERENCED_PARAMETER(driver);
	status = WdfFdoInitQueryProperty(init, DevicePropertyHardwareID,
		sizeof(hardware_ids), hardware_ids, &bytes);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	for (PWCHAR id = hardware_ids; *id; id += wcslen(id) + 1)
	{
		control |= _wcsicmp(id, L"HID\\FakerInput&Col05") == 0;
		mouse |= _wcsicmp(id, L"HID\\FakerInput&Col04") == 0;
	}
	if (!control && !mouse)
	{
		return STATUS_SUCCESS;
	}
	WdfFdoInitSetFilter(init);
	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, device_state);
	if (control)
	{
		WDF_FILEOBJECT_CONFIG files;
		WDF_FILEOBJECT_CONFIG_INIT(&files, WDF_NO_EVENT_CALLBACK,
			WDF_NO_EVENT_CALLBACK, cleanup_file);
		files.FileObjectClass = WdfFileObjectWdfCannotUseFsContexts;
		WdfDeviceInitSetFileObjectConfig(init, &files, WDF_NO_OBJECT_ATTRIBUTES);
		attributes.SynchronizationScope = WdfSynchronizationScopeDevice;
		attributes.ExecutionLevel = WdfExecutionLevelPassive;
	}
	status = WdfDeviceCreate(&init, &attributes, &device);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchParallel);
	if (control)
	{
		static const UCHAR sizes[] = {9, 4, 8, 7};
		device_state *state = get_state(device);
		for (ULONG i = 0; i < 4; ++i)
		{
			state->release_reports[i][0] = 64;
			state->release_reports[i][1] = sizes[i];
			state->release_reports[i][2] = (UCHAR)(i + 1);
		}
		queue.EvtIoWrite = write_report;
		queue.EvtIoDeviceControl = control_report;
	}
	else
	{
		queue.EvtIoInternalDeviceControl = mouse_control;
	}
	return WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry) {
	WDF_DRIVER_CONFIG config;
	WDF_DRIVER_CONFIG_INIT(&config, add_device);
	return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
