#pragma once

/* Monotonic high-resolution time in seconds (arbitrary epoch).
   Independent of Raylib so it works in headless benchmark mode. */
double TimerNow(void);
