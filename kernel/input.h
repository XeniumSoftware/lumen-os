#pragma once
void idt_init(void);
void mouse_init(void);
int  mouse_pending(void);                  /* events queued? (call with IRQs off) */
int  mouse_pop(int *x, int *y, int *buttons);
int  kbd_pending(void);
int  kbd_pop(char *c);
void timer_init(void);
unsigned long timer_ticks(void);
