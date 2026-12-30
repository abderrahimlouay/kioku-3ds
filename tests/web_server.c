// The console's web server on this computer, for check_web.py: web_server PORT INCOMING OUTGOING [LANGUAGE]
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include "../src/core/core.h"
static volatile int over;
static void stop(int s) { (void)s; over = 1; }
int main(int argc, char **v)
{
    static Web w;
    signal(SIGTERM, stop);
    if (argc > 4) settings.language = atoi(v[4]);
    if (!web_start(&w, atoi(v[1]), 4821, v[2], v[3])) return 2;
    puts("ready"); fflush(stdout);
    while (!over && !w.stopped) { web_step(&w); usleep(2000); }
    printf("files %d stopped %d\n", w.files, w.stopped);
    web_stop(&w);
    return 0;
}
