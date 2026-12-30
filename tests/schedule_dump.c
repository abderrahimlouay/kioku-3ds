// Prints what schedule() does with random histories, for check_schedule.py.
#include <stdio.h>
#include <stdlib.h>
#include "../src/core/core.h"
Settings settings; // English
int main(void)
{
    Schedule o = {.9, {60, 600}, 600, 36500, false};
    for (int i = 0; i < 3000; i++) {
        srand(i); Card c = {.id = i}; int64_t now = 1800000000 / DAY * DAY + DAY / 2; o.retention = i % 2 ? .9 : .8;
        printf("card %g\n", o.retention);
        for (int j = 0; j < 12; j++) {
            int g = 1 + rand() % 4; Card out[4]; schedule(&o, &c, now, out); c = out[g - 1];
            printf("%lld %d %d %d %.12g %.12g %lld\n", (long long)now, g, c.state, c.step, c.stability, c.difficulty, c.state == REVIEW ? (long long)(day_of(c.due) - day_of(now)) * DAY : (long long)(c.due - now));
            now += rand() % 4 == 0 ? 300 : (int64_t)DAY * (1 + rand() % 60); now = now / DAY * DAY + (now % DAY >= DAY / 2 && now % DAY < DAY / 2 + 9000 ? now % DAY : DAY / 2);
        }
    }
}
