// CYD hardware: display, backlight, touch and speaker.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

extern LGFX_Device display;

void cydBegin();
bool cydTouch(int& x, int& y);  // true while the screen is touched
bool cydBootPressed();
void cydTone(uint32_t hz);      // 0 = off
