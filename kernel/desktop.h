#pragma once
#define DOCK_N 6
void desktop_wallpaper(void);
void desktop_menubar(const char *app);
void desktop_dock(unsigned running);
/* >=0 dock icon index, -2 dock background (swallow click), -1 not on dock */
int  desktop_dock_hit(int x, int y);
