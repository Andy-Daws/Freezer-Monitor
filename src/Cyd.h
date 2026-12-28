// CYD hardware: display, backlight, tap detection and speaker.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

extern LGFX_Device display;

void cydBegin();
bool cydTapped();          // screen touched or BOOT pressed
void cydTone(uint32_t hz); // 0 = off
