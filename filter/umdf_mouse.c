#include <windows.h>
#include <wdf.h>
#include <ntddmou.h>
#include <initguid.h>
#include "../FakerInput/mouse_report.h"

DEFINE_GUID(mouse_interface, 0x378de44c, 0x56ef, 0x11d1,
	0xbc, 0x8c, 0x00, 0xa0, 0xc9, 0x14, 0x05, 0xdd);

typedef struct mouse_state {
	WDFIOTARGET target;
	UCHAR buttons;
} mouse_state;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(mouse_state, get_mouse)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD add_device;
EVT_WDF_DEVICE_PREPARE_HARDWARE prepare_hardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE release_hardware;
EVT_WDF_IO_QUEUE_IO_READ read_input;
EVT_WDF_IO_QUEUE_IO_STOP stop_read;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL control;
EVT_WDF_REQUEST_COMPLETION_ROUTINE read_complete;

VOID read_complete(WDFREQUEST request, WDFIOTARGET target,
	PWDF_REQUEST_COMPLETION_PARAMS params, WDFCONTEXT context) {
	mouse_state *state = (mouse_state *)context;
	NTSTATUS status = params->IoStatus.Status;
	ULONG_PTR information = 0;
	UNREFERENCED_PARAMETER(target);
	if (NT_SUCCESS(status))
	{
		PUCHAR data = (PUCHAR)WdfMemoryGetBuffer(params->Parameters.Read.Buffer, NULL);
		if (params->IoStatus.Information != sizeof(mouse_report) || data[0] != 4)
		{
			status = STATUS_DEVICE_DATA_ERROR;
		}
		else
		{
			mouse_report report;
			RtlCopyMemory(&report, data, sizeof(report));
			MOUSE_INPUT_DATA packet = {0};
			UCHAR buttons = report.buttons & 31;
			UCHAR changed = buttons ^ state->buttons;
			for (ULONG i = 0; i < 5; ++i)
			{
				if (changed & (1 << i))
				{
					packet.ButtonFlags |= (USHORT)(1 << (i * 2 + ((buttons & (1 << i)) ? 0 : 1)));
				}
			}
			packet.Flags = report.absolute ? MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP : MOUSE_MOVE_RELATIVE;
			packet.LastX = report.absolute ? ((ULONG)report.x * 65535) / 32767 : (SHORT)report.x;
			packet.LastY = report.absolute ? ((ULONG)report.y * 65535) / 32767 : (SHORT)report.y;
			// Windows drops zero-coordinate motion; one normalized unit stays in the origin pixel.
			if (report.absolute && !packet.LastX && !packet.LastY)
			{
				packet.LastX = 1;
			}
			if (report.wheel || report.horizontal_wheel)
			{
				packet.ButtonFlags |= report.wheel ? MOUSE_WHEEL : MOUSE_HWHEEL;
				packet.ButtonData = (USHORT)((report.wheel ? report.wheel : report.horizontal_wheel) * WHEEL_DELTA);
			}
			state->buttons = buttons;
			RtlCopyMemory(data, &packet, sizeof(packet));
			information = sizeof(packet);
			if (report.wheel && report.horizontal_wheel)
			{
				MOUSE_INPUT_DATA horizontal = {0};
				horizontal.ButtonFlags = MOUSE_HWHEEL;
				horizontal.ButtonData = (USHORT)(report.horizontal_wheel * WHEEL_DELTA);
				RtlCopyMemory(data + information, &horizontal, sizeof(horizontal));
				information += sizeof(horizontal);
			}
		}
	}
	WdfRequestCompleteWithInformation(request, status, information);
}

VOID read_input(WDFQUEUE queue, WDFREQUEST request, size_t length) {
	mouse_state *state = get_mouse(WdfIoQueueGetDevice(queue));
	WDFMEMORY memory;
	WDFMEMORY_OFFSET offset = {0, sizeof(mouse_report)};
	PVOID buffer;
	NTSTATUS status;
	UNREFERENCED_PARAMETER(length);
	if (WdfRequestGetRequestorMode(request) != KernelMode)
	{
		WdfRequestComplete(request, STATUS_PRIVILEGE_NOT_HELD);
		return;
	}
	status = WdfRequestRetrieveOutputBuffer(request, 2 * sizeof(MOUSE_INPUT_DATA), &buffer, NULL);
	if (!NT_SUCCESS(status))
	{
		WdfRequestComplete(request, status);
		return;
	}
	status = WdfRequestRetrieveOutputMemory(request, &memory);
	if (NT_SUCCESS(status))
	{
		status = WdfIoTargetFormatRequestForRead(state->target, request, memory, &offset, NULL);
	}
	if (!NT_SUCCESS(status))
	{
		WdfRequestComplete(request, status);
		return;
	}
	WdfRequestSetCompletionRoutine(request, read_complete, state);
	if (!WdfRequestSend(request, state->target, NULL))
	{
		WdfRequestComplete(request, WdfRequestGetStatus(request));
	}
}

VOID stop_read(WDFQUEUE queue, WDFREQUEST request, ULONG flags) {
	UNREFERENCED_PARAMETER(queue);
	UNREFERENCED_PARAMETER(flags);
	WdfRequestCancelSentRequest(request);
}

VOID control(WDFQUEUE queue, WDFREQUEST request, size_t output_size,
	size_t input_size, ULONG code) {
	if (code == IOCTL_MOUSE_QUERY_ATTRIBUTES)
	{
		PMOUSE_ATTRIBUTES attributes;
		NTSTATUS status = WdfRequestRetrieveOutputBuffer(request,
			sizeof(*attributes), (PVOID *)&attributes, NULL);
		if (NT_SUCCESS(status))
		{
			RtlZeroMemory(attributes, sizeof(*attributes));
			attributes->MouseIdentifier = 3;
			attributes->NumberOfButtons = 5;
			attributes->SampleRate = 100;
			attributes->InputDataQueueLength = 100;
		}
		WdfRequestCompleteWithInformation(request, status,
			NT_SUCCESS(status) ? sizeof(*attributes) : 0);
		return;
	}
	WDFMEMORY input = NULL, output = NULL;
	WDF_MEMORY_DESCRIPTOR input_memory, output_memory;
	ULONG_PTR transferred = 0;
	NTSTATUS status = STATUS_SUCCESS;
	if (input_size)
	{
		status = WdfRequestRetrieveInputMemory(request, &input);
	}
	if (NT_SUCCESS(status) && output_size)
	{
		status = WdfRequestRetrieveOutputMemory(request, &output);
	}
	if (NT_SUCCESS(status))
	{
		WDF_MEMORY_DESCRIPTOR_INIT_HANDLE(&input_memory, input, NULL);
		WDF_MEMORY_DESCRIPTOR_INIT_HANDLE(&output_memory, output, NULL);
		// Function-driver opens do not carry HIDCLASS file context; use the lower file target.
		status = WdfIoTargetSendIoctlSynchronously(
			get_mouse(WdfIoQueueGetDevice(queue))->target, request, code,
			input ? &input_memory : NULL, output ? &output_memory : NULL, NULL, &transferred);
	}
	WdfRequestCompleteWithInformation(request, status, transferred);
}

NTSTATUS prepare_hardware(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated) {
	WDF_IO_TARGET_OPEN_PARAMS parameters;
	UNREFERENCED_PARAMETER(raw);
	UNREFERENCED_PARAMETER(translated);
	WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_FILE(&parameters, NULL);
	return WdfIoTargetOpen(get_mouse(device)->target, &parameters);
}

NTSTATUS release_hardware(WDFDEVICE device, WDFCMRESLIST resources) {
	UNREFERENCED_PARAMETER(resources);
	WdfIoTargetClose(get_mouse(device)->target);
	return STATUS_SUCCESS;
}

NTSTATUS add_device(WDFDRIVER driver, PWDFDEVICE_INIT init) {
	WDFDEVICE device;
	WDFQUEUE reads;
	WDF_OBJECT_ATTRIBUTES attributes;
	WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
	WDF_IO_QUEUE_CONFIG queue;
	UNREFERENCED_PARAMETER(driver);
	WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
	callbacks.EvtDevicePrepareHardware = prepare_hardware;
	callbacks.EvtDeviceReleaseHardware = release_hardware;
	WdfDeviceInitSetPnpPowerEventCallbacks(init, &callbacks);
	WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, mouse_state);
	NTSTATUS status = WdfDeviceCreate(&init, &attributes, &device);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
	attributes.ParentObject = device;
	status = WdfIoTargetCreate(device, &attributes, &get_mouse(device)->target);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	WDF_IO_QUEUE_CONFIG_INIT(&queue, WdfIoQueueDispatchSequential);
	queue.EvtIoRead = read_input;
	queue.EvtIoStop = stop_read;
	status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, &reads);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	status = WdfDeviceConfigureRequestDispatching(device, reads, WdfRequestTypeRead);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchParallel);
	queue.EvtIoDeviceControl = control;
	status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
	if (!NT_SUCCESS(status))
	{
		return status;
	}
	return WdfDeviceCreateDeviceInterface(device, &mouse_interface, NULL);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry) {
	WDF_DRIVER_CONFIG config;
	WDF_DRIVER_CONFIG_INIT(&config, add_device);
	return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
