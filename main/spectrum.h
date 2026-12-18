#pragma once

#include <stdbool.h>
#include <math.h>

typedef struct {
    int low, high; // hundredths of a cent per kWh
    int hue, sweep; // signed degrees, including full turns
    int low_s, high_s, low_v, high_v;
    bool enabled;
} spectrum_t;

static inline int spectrum_channel(double phase, double saturation, double value)
{
    double ramp = fabs(phase - 3.0) - 1.0;
    if (ramp < 0) ramp = 0;
    if (ramp > 1) ramp = 1;
    return (int)round(255 * value * (1 - saturation * (1 - ramp)));
}

static inline void spectrum_rgb(spectrum_t s, double price, int *r, int *g, int *b)
{
    double tick = round(price * 100);
    double t = tick <= s.low ? 0 : tick >= s.high ? 1 :
               (tick - s.low) / (s.high - s.low);
    double h = (s.hue + t * s.sweep + 360) / 60;
    if (h >= 6) h -= 6;
    double sat = (s.low_s + t * (s.high_s - s.low_s)) / 100;
    double val = (s.low_v + t * (s.high_v - s.low_v)) / 100;
    *r = spectrum_channel(h, sat, val);
    *g = spectrum_channel(h >= 2 ? h - 2 : h + 4, sat, val);
    *b = spectrum_channel(h >= 4 ? h - 4 : h + 2, sat, val);
}
