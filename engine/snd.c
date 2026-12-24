// Bộ trộn tiếng chung. Chưa viết: mọi lần mở đều báo không có loa.
#include "nt_ext.h"
SndVoice *snd_open(SndFill fill, void *who, int rate, int channels) { (void)fill; (void)who; (void)rate; (void)channels; return NULL; }
void snd_start(SndVoice *v) { (void)v; }
void snd_stop(SndVoice *v) { (void)v; }
void snd_close(SndVoice *v) { (void)v; }
void snd_volume(SndVoice *v, float left, float right) { (void)v; (void)left; (void)right; }
int snd_latency_frames(void) { return 0; }
