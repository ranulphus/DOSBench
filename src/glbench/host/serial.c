/* serial.c - GLBENCH's host build only: what results.c sends to COM1 on DOS (the HAL's polled UART) goes to
 * stdout, where dgk's own HX- lines go on the desktop. */
#include "mga/serial.h"
#include <stdio.h>

void serial_puts(const char *s)
{
    fputs(s, stdout);
}
