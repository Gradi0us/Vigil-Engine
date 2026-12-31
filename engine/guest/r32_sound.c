// X3DAudio DSP calculations only. No audio endpoint or playback required.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <math.h>

#define CHECK(test) do { if (!(test)) { printf("FAIL line %d  %s\n", __LINE__, #test); return 1; } } while (0)

// Packed X3DAudio ABI, including the pointer-sized fields on both guest widths.
#pragma pack(push, 1)
typedef struct {
    float front[3], top[3], pos[3], vel[3];
    void *cone;
} Listener;
typedef struct {
    void *cone;
    float front[3], top[3], pos[3], vel[3], radius, inner_angle;
    UINT32 channels;
    float channel_radius;
    float *azimuths;
    void *volume, *lfe, *direct, *reflected, *reverb;
    float scale, doppler;
} Emitter;
typedef struct {
    float *matrix, *delay;
    UINT32 src, dst;
    float direct, reflected, reverb, doppler, angle, distance, ve, vl;
} Dsp;
#pragma pack(pop)
typedef HRESULT (__cdecl *Initialize)(UINT32, float, BYTE *);
typedef void (__cdecl *Calculate)(const BYTE *, const Listener *, const Emitter *, UINT32, Dsp *);
enum { DIRECT = 4, REFLECTED = 8, REVERB = 16, DOPPLER = 32, ANGLE = 64 };

int main(void) {
    HMODULE module = LoadLibraryA("xaudio2_9.dll");
    CHECK(module);
    Initialize init = (Initialize)(void *)GetProcAddress(module, "X3DAudioInitialize");
    Calculate calc = (Calculate)(void *)GetProcAddress(module, "X3DAudioCalculate");
    CHECK(init && calc);
    BYTE handle[20];
    CHECK(init(3, 340.f, handle) == S_OK);
    Listener listener = { .front = {0, 0, 1}, .top = {0, 1, 0} };
    Emitter emitter = { .front = {0, 0, -1}, .top = {0, 1, 0}, .pos = {0, 0, 1},
                        .channels = 1, .scale = 2, .doppler = 1 };
    Dsp dsp = { .src = 1, .dst = 2, .angle = -7, .doppler = -5 };
    calc(handle, &listener, &emitter, DIRECT | REFLECTED | REVERB, &dsp);
    CHECK(dsp.angle == -7 && dsp.doppler == -5 && dsp.distance == 1);
    CHECK(dsp.direct == .875f && dsp.reflected == .75f && dsp.reverb == .5f);

    // The preceding float below 340 differs by 2^-15, so the limiting
    // approach ratio with a stationary listener is 340 * 32768.
    const float sonic = 340.f * 32768.f;
    const struct { float source, listener, scale, ratio; } cases[] = {
        {-34, 85, .5f, 382.5f / 323}, {-339, 0, 1, 340}, {1000, 0, 1, .5f},
        {0, 1000, 1, 2}, {-340, 0, 1, sonic}, {0, -340, 1, 1.f / sonic},
        {-500, -500, 2, 1}, {-200, 0, 0, 1}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        emitter.vel[2] = cases[i].source;
        listener.vel[2] = cases[i].listener;
        emitter.doppler = cases[i].scale;
        calc(handle, &listener, &emitter, DOPPLER, &dsp);
        CHECK(fabsf(dsp.doppler / cases[i].ratio - 1) < .00001f);
        CHECK(dsp.angle == -7 && dsp.distance == 1 && dsp.direct == .875f);
    }
    calc(handle, &listener, &emitter, ANGLE, &dsp);
    CHECK(dsp.angle == 0 && dsp.distance == 1);
    emitter.pos[2] = 0;
    emitter.doppler = 1;
    calc(handle, &listener, &emitter, DOPPLER | ANGLE, &dsp);
    CHECK(dsp.distance == 0 && dsp.doppler == 1);
    CHECK(fabsf(dsp.angle - 1.57079633f) < .00001f);
    FreeLibrary(module);
    puts("PASS r32_sound");
    return 0;
}
