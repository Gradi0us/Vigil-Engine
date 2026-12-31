// Silent X3DAudio spatial DSP probe. Uses the Windows SDK definitions on both guest widths.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <x3daudio.h>
#include <cmath>
#include <cstdio>

static int failures, checks;
static void check(int line, unsigned index, float actual, float expected) {
    checks++;
    if (!(std::fabs(actual - expected) < 0.00002f)) {
        std::printf("FAIL r40_sound line=%d slot=%u got=%.7g expected=%.7g\n", line, index, actual, expected);
        failures++;
    }
}

int main() {
    HMODULE dll = LoadLibraryW(L"xaudio2_9.dll");
    if (!dll) return 2;
    decltype(&X3DAudioInitialize) init;
    decltype(&X3DAudioCalculate) calc;
    FARPROC p = GetProcAddress(dll, "X3DAudioInitialize");
    memcpy(&init, &p, sizeof init);
    p = GetProcAddress(dll, "X3DAudioCalculate");
    memcpy(&calc, &p, sizeof calc);
    if (!init || !calc) return 3;

    X3DAUDIO_LISTENER listener = {};
    listener.OrientFront.z = listener.OrientTop.y = 1;
    X3DAUDIO_EMITTER em = {};
    em.OrientFront.z = em.OrientTop.y = em.CurveDistanceScaler = em.DopplerScaler = 1;
    em.ChannelCount = 1;
    X3DAUDIO_DSP_SETTINGS dsp = {};
    float matrix[17], delays[3];
    dsp.pMatrixCoefficients = matrix;
    dsp.pDelayTimes = delays;
    const unsigned zero = X3DAUDIO_CALCULATE_ZEROCENTER;
    const unsigned bass = X3DAUDIO_CALCULATE_REDIRECT_TO_LFE;
    const unsigned delay = X3DAUDIO_CALCULATE_DELAY;
    auto run = [&](int line, unsigned mask, unsigned flags, float x, float y, float z,
                   const float (&expected)[16], float left = 0, float right = 0) {
        X3DAUDIO_HANDLE h;
        if (init(mask, 340.f, h) != S_OK) { failures++; return; }
        unsigned dst = 0;
        for (unsigned bits = mask; bits; bits &= bits - 1) dst++;
        dsp.DstChannelCount = dst;
        dsp.SrcChannelCount = em.ChannelCount;
        em.Position = { x, y, z };
        for (float &f : matrix) f = -1;
        for (float &f : delays) f = -1;
        dsp.DopplerFactor = -3;
        calc(h, &listener, &em, X3DAUDIO_CALCULATE_MATRIX | flags, &dsp);
        const unsigned count = dst * em.ChannelCount;
        for (unsigned i = 0; i < count; ++i) check(line, i, matrix[i], expected[i]);
        check(line, count, matrix[count], -1);
        check(line, 20, delays[0], flags & delay ? left : -1);
        check(line, 21, delays[1], flags & delay ? right : -1);
        check(line, 22, delays[2], -1);
        check(line, 23, dsp.DopplerFactor, -3);
    };

    run(__LINE__, SPEAKER_MONO, 0, 0, 0, 2, {.5f});
    run(__LINE__, SPEAKER_STEREO, delay, 0, 0, 1, {.5f,.5f});
    run(__LINE__, SPEAKER_STEREO, delay, 1, 0, 1, {.20710678f,.5f}, .70710678f);
    run(__LINE__, SPEAKER_STEREO, delay, -1, 1, 0, {.70710678f,0}, 0, 1);
    run(__LINE__, SPEAKER_STEREO, delay, 0, 0, 0, {.5f,.5f});
    run(__LINE__, SPEAKER_STEREO, 0, 0, 0, -1, {.5f,.5f});
    run(__LINE__, SPEAKER_2POINT1, 0, 0, 1, 0, {.5f,.5f,0});
    run(__LINE__, SPEAKER_QUAD, 0, 0, 0, -1, {0,0,.5f,.5f});
    run(__LINE__, SPEAKER_SURROUND, 0, 1, 0, 0, {0,.6339746f,0,.3660254f});
    run(__LINE__, SPEAKER_4POINT1, 0, -1, 0, 0, {.5f,0,0,.5f,0});
    run(__LINE__, SPEAKER_5POINT1, 0, 1, 0, 0, {0,.5f,0,0,0,.5f});
    run(__LINE__, SPEAKER_5POINT1_SURROUND, 0, -1, 0, 0, {1,0,0,0,0,0});
    run(__LINE__, SPEAKER_5POINT1_SURROUND, 0, -1, 0, -.001f, {0,0,0,0,.9995f,.0005f});
    run(__LINE__, SPEAKER_7POINT1, zero, 0, 0, 1, {0,0,0,0,0,0,.5f,.5f});
    run(__LINE__, SPEAKER_7POINT1_SURROUND, 0, -1, 0, -1, {0,0,0,0,.70710678f,0,0,0});
    run(__LINE__, SPEAKER_5POINT1, zero, 0, 0, 0, {.25f,.25f,0,0,.25f,.25f});
    em.InnerRadius = 1;
    run(__LINE__, SPEAKER_5POINT1, 0, 0, 0, .5f, {0,0,.70710678f,0,.1464466f,.1464466f});
    run(__LINE__, SPEAKER_5POINT1, 0, 0, 0, .25f, {.1f,.1f,.399728f,0,.200136f,.200136f});
    em.InnerRadiusAngle = .4f;
    run(__LINE__, SPEAKER_5POINT1, 0, 0, .5f, .5f, {0,0,.67054f,0,.16473f,.16473f});
    em.InnerRadius = em.InnerRadiusAngle = 0;
    X3DAUDIO_DISTANCE_CURVE_POINT pts[] = {{0,.375f},{1,.125f}};
    X3DAUDIO_DISTANCE_CURVE curve = {pts, 2};
    em.pVolumeCurve = &curve;
    run(__LINE__, SPEAKER_5POINT1, bass, 0, 0, .5f, {0,0,.25f,1,0,0});
    em.pVolumeCurve = nullptr;
    em.pLFECurve = &curve;
    run(__LINE__, SPEAKER_5POINT1, bass | zero, 0, 0, .5f, {.5f,.5f,0,.25f,0,0});
    em.ChannelCount = 2;
    em.ChannelRadius = 1;
    float az[] = {1.5f * X3DAUDIO_PI, .5f * X3DAUDIO_PI};
    em.pChannelAzimuths = az;
    run(__LINE__, SPEAKER_2POINT1, bass, 0, 0, 0, {1,0,0,1,.1875f,.1875f});
    az[1] = X3DAUDIO_2PI;
    run(__LINE__, SPEAKER_2POINT1, 0, 0, 0, 0, {1,0,0,0,0,.375f});
    FreeLibrary(dll);
    std::printf("%s r40_sound checks=%d errors=%d\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
