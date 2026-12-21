#pragma once
#include <stdint.h>

#pragma pack(push, 1)
typedef struct mouse_report {
	uint8_t report_id;
	uint8_t buttons;
	uint16_t x;
	uint16_t y;
	int8_t wheel;
	uint8_t absolute;
	int8_t horizontal_wheel;
} mouse_report;
#pragma pack(pop)
