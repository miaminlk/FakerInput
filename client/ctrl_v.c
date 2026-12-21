#include <windows.h>
#include <stdio.h>
#include "fakerinput_client.h"

int main(void) {
	fakerinput_context *context = fakerinput_create_context();
	if (!context)
	{
		fprintf(stderr, "Open failed (%lu)\n", GetLastError());
		return 1;
	}
	const fakerinput_event paste[] = {
		{FAKERINPUT_KEY_DOWN, 0xe0, 0}, // Left Ctrl
		{FAKERINPUT_KEY_DOWN, 0x19, 0}, // V
		{FAKERINPUT_KEY_UP, 0x19, 0},
		{FAKERINPUT_KEY_UP, 0xe0, 0}
	};
	uint32_t sent = fakerinput_send(context, paste, ARRAYSIZE(paste));
	if (sent != ARRAYSIZE(paste))
	{
		fprintf(stderr, "Stopped at event %u (%lu)\n", sent, GetLastError());
	}
	fakerinput_destroy_context(context);
	return sent == ARRAYSIZE(paste) ? 0 : 1;
}
