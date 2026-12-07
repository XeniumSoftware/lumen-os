#pragma once
#define DOCK_N 7
#define TASKBAR_H 46

enum { TB_WINDOWS = 0, TB_MACOS = 1 };

struct desktop_qs {
    int open;
    int wifi, bt, airplane, saver, night, hotspot;
    int bright, vol;
    int bat_pct;
    int tb_style;
    int wifi_page;
    int wifi_sel;
};

void desktop_wallpaper(void);
void desktop_set_wallpaper(int id);
int  desktop_get_wallpaper(void);
void desktop_menubar(const char *app);
void desktop_dock(unsigned running, int start_open, int disp, int tb_style, int bat_pct);
/* >=0 running app, -3 start, -4 disp1, -5 disp2, -6 tray/qs, -2 bg, -1 miss */
int  desktop_dock_hit(int x, int y, unsigned running, int tb_style);
void desktop_dock_rect(int tb_style, unsigned running, int *x, int *y, int *w, int *h);

void desktop_start_menu(void);
int  desktop_start_hit(int x, int y);
void desktop_start_rect(int *x, int *y, int *w, int *h);

void desktop_ctx_menu(int mx, int my);
int  desktop_ctx_hit(int x, int y, int mx, int my);
void desktop_ctx_rect(int mx, int my, int *x, int *y, int *w, int *h);

void desktop_qs_menu(const struct desktop_qs *qs);
int  desktop_qs_hit(int x, int y, struct desktop_qs *qs);
int  desktop_qs_drag(int x, int y, struct desktop_qs *qs, int which);
void desktop_qs_rect(int *x, int *y, int *w, int *h);
