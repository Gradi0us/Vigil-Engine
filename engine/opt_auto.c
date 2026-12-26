#include "toi_uu.h"
#include <math.h>
#include <stdlib.h>

static const int ratios[] = { 50, 55, 67, 75, 85, 100 };

static int compare_ms(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

// Hai lần đo cùng cảnh. Loại chênh lệch dưới 2% để tránh nhận nhiễu là lợi ích.
void optics_calibrate(OpticsAuto *a, int ceiling, int fps, bool busy,
                      double native_ms, int probe_ratio, double probe_ms) {
    *a = (OpticsAuto){ .ratio = 100 };
    if (!busy || fps <= 0 || !optics_ratio(ceiling) || !optics_ratio(probe_ratio) ||
        probe_ratio == 100 || !isfinite(native_ms) || !isfinite(probe_ms) ||
        probe_ms <= 0 || native_ms <= 0) return;
    double area = probe_ratio * probe_ratio / 10000.;
    double dependent = (native_ms - probe_ms) / (1 - area);
    if (native_ms - probe_ms < native_ms * .02 || dependent > native_ms * 1.05) return;
    a->budget = 1000. / fps;
    a->calibrated = true;
    a->ratio = a->ceiling = ceiling;
    a->filter = 4;
}

void optics_frame(OpticsAuto *a, double gpu_ms, bool generated, bool compiled) {
    if (!a->calibrated || generated) return;
    if (compiled) a->dirty = true;
    else if (!isfinite(gpu_ms) || gpu_ms <= 0) {
        *a = (OpticsAuto){ .ratio = 100 };
        return;
    }
    if (a->age < 240) a->age++;
    a->ms[a->count++] = gpu_ms;
    if (a->count != 120) return;
    a->count = 0;
    if (a->dirty) {
        a->dirty = false;
        a->hot = a->cool = 0;
        return;
    }
    qsort(a->ms, 120, sizeof(double), compare_ms);
    double p95 = a->ms[113];
    a->hot = p95 > .95*a->budget ? a->hot + 1 : 0;
    a->cool = p95 < .75*a->budget ? a->cool + 1 : 0;
    if (a->age < 240 || (a->hot < 2 && a->cool < 4)) return;
    int i = 0;
    while (ratios[i] < a->ratio) i++;
    if (a->hot >= 2) {
        if (a->ratio < 100 && a->filter > 3) a->filter--;
        else if (i > 0) a->ratio = ratios[i-1];
    } else if (a->ratio < a->ceiling) a->ratio = ratios[i+1];
    else if (a->filter < 4) a->filter++;
    a->age = a->hot = a->cool = 0;
}
