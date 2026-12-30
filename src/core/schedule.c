// FSRS-6 with its default weights, checked against the reference implementation (tests/check_schedule.py).
#include <math.h>
#include <stdio.h>
#include "core.h"

static const double w[21] = {0.212, 1.2931, 2.3065, 8.2956, 6.4133, 0.8334, 3.0194, 0.001, 1.8722, 0.1666, 0.796,
    1.4835, 0.0614, 0.2629, 1.6483, 0.6014, 1.8729, 0.5425, 0.0912, 0.0658, 0.1542};

int64_t day_of(int64_t time)
{
    int64_t t = time - 4 * 3600;
    return t >= 0 ? t / DAY : -((-t + DAY - 1) / DAY);
}
int64_t day_start(int64_t day) { return day * DAY + 4 * 3600; }

static double limit(double v, double low, double high) { return v < low ? low : v > high ? high : v; }
static double factor(void) { return pow(0.9, -1 / w[20]) - 1; }
static double first_difficulty(int rating) { return w[4] - exp(w[5] * (rating - 1)) + 1; }

static double next_difficulty(double d, int rating)
{
    double moved = d + (10 - d) * -(w[6] * (rating - 3)) / 9;
    return limit(w[7] * first_difficulty(EASY) + (1 - w[7]) * moved, 1, 10);
}

static double same_day(double s, int rating)
{
    double grow = exp(w[17] * (rating - 3 + w[18])) * pow(s, -w[19]);
    if (rating != AGAIN && grow < 1) grow = 1;
    return fmax(s * grow, 0.001);
}

static double next_stability(double s, double d, double days, int rating)
{
    double r = pow(1 + factor() * days / s, -w[20]);
    if (rating == AGAIN) {
        double forgot = w[11] * pow(d, -w[12]) * (pow(s + 1, w[13]) - 1) * exp((1 - r) * w[14]);
        return fmax(fmin(forgot, s / exp(w[17] * w[18])), 0.001);
    }
    double grow = exp(w[8]) * (11 - d) * pow(s, -w[9]) * (exp((1 - r) * w[10]) - 1);
    if (rating == HARD) grow *= w[15];
    if (rating == EASY) grow *= w[16];
    return fmax(s * (1 + grow), 0.001);
}

static int interval_days(const Schedule *o, double s)
{
    return (int)limit(rint(s / factor() * (pow(o->retention, -1 / w[20]) - 1)), 1, o->max_days);
}

// Spreads cards learned together over a few days. The same card gets the same shift, so the button tells the truth.
static int spread(const Schedule *o, const Card *c, int days)
{
    if (!o->fuzz || days < 3) return days;
    double around = 1 + 0.15 * limit(days - 2.5, 0, 4.5) + 0.1 * limit(days - 7, 0, 13) + 0.05 * fmax(days - 20, 0);
    int low = (int)fmax(2, rint(days - around)), high = (int)fmin(o->max_days, rint(days + around));
    uint32_t h = (uint32_t)(c->id ^ c->id >> 32) * 2654435761u + (uint32_t)c->reps * 40503u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return high > low ? low + (int)(h % (uint32_t)(high - low + 1)) : days;
}

void schedule(const Schedule *o, const Card *card, int64_t now, Card out[4])
{
    int days[4] = {0};
    int64_t today = day_of(now), since = today - day_of(card->last);
    for (int rating = AGAIN; rating <= EASY; rating++) {
        Card *c = &out[rating - 1];
        *c = *card;
        if (card->stability <= 0) {
            c->stability = w[rating - 1];
            c->difficulty = limit(first_difficulty(rating), 1, 10);
        } else {
            c->stability = since < 1 ? same_day(card->stability, rating) : next_stability(card->stability, card->difficulty, (double)since, rating);
            c->difficulty = next_difficulty(card->difficulty, rating);
        }
        c->last = now;
        c->reps++;
        int wait = 0; // seconds; 0 means whole days
        if (card->state == REVIEW) {
            if (rating == AGAIN) { c->state = RELEARNING; c->step = 0; c->lapses++; wait = o->relearn; }
        } else if (card->state == RELEARNING) {
            if (rating == AGAIN) { c->step = 0; wait = o->relearn; }
            else if (rating == HARD) wait = o->relearn * 3 / 2;
        } else {
            int step = card->state == NEW ? 0 : card->step;
            c->state = LEARNING;
            c->step = step;
            if (rating == AGAIN) { c->step = 0; wait = o->learn[0]; }
            else if (step < 2 && rating == HARD) wait = step ? o->learn[1] : (o->learn[0] + o->learn[1]) / 2;
            else if (rating == GOOD && step == 0) { c->step = 1; wait = o->learn[1]; }
        }
        if (wait) c->due = now + wait;
        else {
            c->state = REVIEW;
            c->step = 0;
            days[rating - 1] = spread(o, card, interval_days(o, c->stability));
        }
    }
    // A better answer never comes back sooner.
    for (int i = 1; i < 4; i++) {
        if (!days[i]) continue;
        if (o->fuzz && days[i - 1] && days[i] <= days[i - 1]) days[i] = days[i - 1] + 1;
        if (days[i] > o->max_days) days[i] = o->max_days;
        out[i].due = day_start(today + days[i]);
    }
}

double sm2_difficulty(double interval, double ease)
{
    double s = fmax(interval, 0.1);
    return limit(11 - (ease - 1) / (exp(w[8]) * pow(s, -w[9]) * expm1(0.1 * w[10])), 1, 10);
}

void interval_text(const Card *c, int64_t now, char *out, size_t size)
{
    if (c->state != REVIEW) {
        int64_t minutes = (c->due - now + 30) / 60;
        if (minutes < 60) snprintf(out, size, _("%d min"), minutes < 1 ? 1 : (int)minutes);
        else snprintf(out, size, _("%.3g h"), minutes / 60.0);
        return;
    }
    int days = (int)(day_of(c->due) - day_of(now));
    if (days < 31) snprintf(out, size, days == 1 ? _("%d day") : _("%d days"), days);
    else if (days < 365) snprintf(out, size, _("%.1f mo"), days / 30.4);
    else snprintf(out, size, _("%.1f yr"), days / 365.0);
}
