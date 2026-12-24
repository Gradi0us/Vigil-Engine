#include "toi_uu.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct { const char *name, *what; u8 def, live; } Info;
static const Info info[OPT_COUNT] = {
#define X(id, name, def, live, what) { name, what, def, live },
    OPTS(X)
#undef X
};
_Atomic u8 vg_opt[OPT_COUNT] = {
#define X(id, name, def, live, what) def,
    OPTS(X)
#undef X
};
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];
static const char *unit[OPT_COUNT];

int opt_find(const char *name) { for (int k = 0; k < OPT_COUNT; k++) if (!strcasecmp(info[k].name, name)) return k; return -1; }
void opt_unit(int id, const char *u) { unit[id] = u; }
__attribute__((constructor)) void opt_init(void) {
    static bool done;
    const char *e = getenv("VIGIL_OPT");
    if (done || !e) return;
    done = true;
    char s[1024]; snprintf(s, sizeof s, "%s", e);
    for (char *save, *p = strtok_r(s, ";, ", &save); p; p = strtok_r(NULL, ";, ", &save)) {
        if (!strcasecmp(p, "tat") || !strcasecmp(p, "bat")) { for (int k = 0; k < OPT_COUNT; k++) vg_opt[k] = p[0] == 'b' || p[0] == 'B'; continue; }
        char *eq = strchr(p, '='); if (eq) *eq = 0;
        int k = opt_find(p);
        if (k < 0) fprintf(stderr, "vigil: không có công tắc \"%s\"\n", p); else vg_opt[k] = !eq || atoi(eq + 1) != 0;
    }
}
void opt_report(FILE *f) {
    fprintf(f, "%-14s %-4s %12s %16s  %s\n", "công tắc", "", "số lần", "tiết kiệm", "việc làm");
    for (int k = 0; k < OPT_COUNT; k++) {
        char gain[48] = "-"; if (vg_opt_gain[k]) snprintf(gain, sizeof gain, "%llu %s", (unsigned long long)vg_opt_gain[k], unit[k] ? unit[k] : "");
        fprintf(f, "%-14s %-4s %12llu %16s  %s\n", info[k].name, vg_opt[k] ? "bật" : "tắt", (unsigned long long)vg_opt_hits[k], gain, info[k].what);
    }
}
