#pragma once
#include "boot.h"
void installer_init(const struct bootinfo *bi);
void installer_draw(int x, int y, int w, int h);
void installer_click(int mx, int my);
