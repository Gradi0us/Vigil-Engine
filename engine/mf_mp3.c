#include "mf_dec.h"
struct Mp3 { int x; };
Mp3 *mp3_new(void) { return NULL; } void mp3_free(Mp3 *m) { (void)m; } void mp3_reset(Mp3 *m) { (void)m; }
bool mp3_head(const u8 *d, size_t n, Mp3Head *h) { (void)d; (void)n; (void)h; return false; }
int mp3_decode(Mp3 *m, const u8 *d, size_t n, float *out) { (void)m; (void)d; (void)n; (void)out; return 0; }
