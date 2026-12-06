#pragma once
void wm_init(void);
void wm_mouse(int x, int y, int buttons);  /* feed one mouse event */
void wm_update(void);                      /* redraw + present if anything changed */
void wm_redraw(void);
void wm_key(char c);               /* keyboard goes to the front window */
void wm_invalidate(void);               /* redraw the terminal window soon */
void wm_invalidate_app(int app);       /* redraw one window (async content arrived) */
