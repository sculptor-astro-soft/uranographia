/* Presentation window while the program loads. */
#ifndef URA_SPLASH_H
#define URA_SPLASH_H

#include <gtk/gtk.h>

void splash_show(const char *datadir, const char *version);
/* How far the loading has gone (0 – 1) and what it is doing now. */
void splash_step(double frac, const char *msg);
void splash_close(void);

#endif
