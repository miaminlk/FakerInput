#pragma once
#include <stdint.h>

#ifdef FAKERINPUT_CLIENT_BUILD
#define FAKERINPUT_API __declspec(dllexport)
#else
#define FAKERINPUT_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fakerinput_context fakerinput_context;

enum fakerinput_event_type {
	FAKERINPUT_KEY_DOWN = 1,       // x = keyboard HID usage, including 0xe0..0xe7
	FAKERINPUT_KEY_UP = 2,
	FAKERINPUT_BUTTON_DOWN = 3,    // x = 1..5 (left, right, middle, X1, X2)
	FAKERINPUT_BUTTON_UP = 4,
	FAKERINPUT_MOVE_RELATIVE = 5,  // x, y = signed deltas
	FAKERINPUT_MOVE_ABSOLUTE = 6,  // x, y = physical pixels on the virtual desktop
	FAKERINPUT_SCROLL = 7,         // x = horizontal, y = vertical, in wheel detents
	FAKERINPUT_MEDIA_DOWN = 8,     // x = consumer HID usage
	FAKERINPUT_MEDIA_UP = 9,
	FAKERINPUT_MOVE_NORMALIZED = 10 // x, y = 0..32767 across the virtual desktop
};

typedef struct fakerinput_event {
	uint32_t type;
	int32_t x;
	int32_t y;
} fakerinput_event;

// Keep one context per independent writer. Serialize calls on the same context.
FAKERINPUT_API fakerinput_context *fakerinput_create_context(void);
// Returns the number accepted before the first error. Use GetLastError on a short result.
FAKERINPUT_API uint32_t fakerinput_send(fakerinput_context *context,
	const fakerinput_event *events, uint32_t count);
FAKERINPUT_API void fakerinput_destroy_context(fakerinput_context *context);

#ifdef __cplusplus
}
#endif
