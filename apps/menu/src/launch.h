#pragma once

#if !defined(PC_SIM) || !PC_SIM
void menu_launch_init(void);
/* 0: continue normal input, -1: activation pending, 1: ready for handoff. */
int menu_launch_poll(int foreground, char app[101]);
#endif
