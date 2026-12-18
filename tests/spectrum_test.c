// Host test: cc tests/spectrum_test.c -lm -o spectrum_test
#include <assert.h>
#include "../main/spectrum.h"

static void expect(spectrum_t s, double price, int red, int green, int blue)
{
    int r, g, b;
    spectrum_rgb(s, price, &r, &g, &b);
    assert(r == red && g == green && b == blue);
}

int main(void)
{
    spectrum_t s = {.low = -1, .high = 1, .hue = 120, .sweep = -120,
                    .low_s = 100, .high_s = 100, .low_v = 100, .high_v = 100};
    expect(s, -50, 0, 255, 0);
    expect(s, -0.006, 0, 255, 0);
    expect(s, 0.004, 255, 255, 0);
    expect(s, 0.01, 255, 0, 0);
    expect(s, 50, 255, 0, 0);
    s.sweep = 240;
    expect(s, 0, 0, 0, 255);
    s.hue = 350;
    s.sweep = 20;
    expect(s, 0, 255, 0, 0);
    s.low_s = 0;
    s.high_v = 0;
    expect(s, 0, 128, 64, 64);
    return 0;
}
