// Tự kiểm tiếng: WASAPI theo sự kiện, XAudio2 có callback, DirectSound, waveOut, X3DAudio. Mã thoát là số mục sai.
//   x86_64-w64-mingw32-gcc -O2 -static -o snd.exe snd.c -lole32 -ldsound -lwinmm -luuid
// Phần nghe được chia thành các đoạn sin cách nhau một quãng lặng, theo thứ tự in ra ở dòng "đoạn". Chạy với VIGIL_WAV=tep.wav rồi đo tần số, độ lớn của từng đoạn.
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <xaudio2.h>
#include <math.h>
#include <stdio.h>

static int fails, checks;
static void check(int ok, const char *name) { checks++; if (!ok) fails++; printf("%s %s\n", ok ? "ok " : "SAI", name); fflush(stdout); }
static void near_to(double got, double want, double off, const char *name) { check(fabs(got - want) <= off, name); if (fabs(got - want) > off) printf("      được %g, cần %g (lệch tối đa %g)\n", got, want, off); }
static double now_ms(void) { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return t.QuadPart * 1000. / f.QuadPart; }
// Máy đang bận thì mọi Sleep đều về trễ, và phép đo theo đồng hồ thật hỏng oan. Một luồng ngủ từng 5 ms ghi lại máy đã trễ bao nhiêu; phép đo nào dựa vào giờ thì cộng đúng phần trễ đó vào sai số cho phép.
static struct { double at, over; } lags[4096]; static volatile LONG lag_n;
static DWORD WINAPI lag_watch(void *x) { (void)x; for (double t = now_ms(); ; ) { Sleep(5); const double n = now_ms(), o = n - t - 6; if (o > 1) { const LONG i = lag_n; lags[i & 4095].at = n; lags[i & 4095].over = o; InterlockedIncrement(&lag_n); } t = n; } return 0; }
static double lag_since(double t) { double s = 0; const LONG n = lag_n; for (LONG i = n > 4096 ? n - 4096 : 0; i < n; i++) if (lags[i & 4095].at >= t) s += lags[i & 4095].over; return s; }
static void on_time(double got, double want, double off, double t0, double per_ms, const char *name) { near_to(got, want, off + lag_since(t0) * 1.5 * per_ms, name); }
static void segment(const char *name, double hz, double left, double right) { Sleep(200); printf("đoạn %s %g %g %g\n", name, hz, left, right); fflush(stdout); }
#pragma pack(push, 1)
typedef struct { float *peak, *rms; UINT32 channels; } Levels; // XAUDIO2FX_VOLUMEMETER_LEVELS
#pragma pack(pop)
static const double TAU = 6.283185307179586;

// ==== WASAPI ====
static void test_wasapi(void) {
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; IAudioClient *ac = NULL; IAudioRenderClient *rc = NULL; IAudioClock *ck = NULL; WAVEFORMATEX *mix = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    check(hr == S_OK && en, "CoCreateInstance MMDeviceEnumerator");
    if (hr) return;
    IMMDeviceCollection *col; UINT n = 0;
    check(IMMDeviceEnumerator_EnumAudioEndpoints(en, eRender, DEVICE_STATE_ACTIVE, &col) == S_OK && IMMDeviceCollection_GetCount(col, &n) == S_OK && n == 1, "EnumAudioEndpoints thấy một loa");
    IMMDeviceCollection_Release(col);
    check(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) == S_OK, "GetDefaultAudioEndpoint");
    IPropertyStore *ps; PROPVARIANT v; PropVariantInit(&v);
    check(IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps) == S_OK && IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v) == S_OK && v.vt == VT_LPWSTR && v.pwszVal[0], "tên thiết bị");
    PropVariantClear(&v); IPropertyStore_Release(ps);
    LPWSTR id = NULL; IMMDevice *same = NULL;
    check(IMMDevice_GetId(dev, &id) == S_OK && IMMDeviceEnumerator_GetDevice(en, id, &same) == S_OK, "GetId rồi GetDevice");
    CoTaskMemFree(id); if (same) IMMDevice_Release(same);
    check(IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac) == S_OK, "Activate IAudioClient");
    UINT32 pad;
    check(IAudioClient_GetCurrentPadding(ac, &pad) == AUDCLNT_E_NOT_INITIALIZED, "chưa Initialize thì báo lỗi");
    check(IAudioClient_GetMixFormat(ac, &mix) == S_OK && mix->nSamplesPerSec == 48000 && mix->nChannels == 2 && mix->wBitsPerSample == 32, "GetMixFormat 48 kHz số thực");
    WAVEFORMATEX odd = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 }, *closest = NULL;
    check(IAudioClient_IsFormatSupported(ac, AUDCLNT_SHAREMODE_SHARED, &odd, &closest) == S_FALSE && closest && closest->nSamplesPerSec == 48000, "IsFormatSupported gợi ý định dạng gần nhất");
    CoTaskMemFree(closest);
    check(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, 0, 0, 0, &odd, NULL) == AUDCLNT_E_UNSUPPORTED_FORMAT, "44,1 kHz không xin đổi thì bị từ chối");
    check(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 100000, 100000, mix, NULL) == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED, "độc quyền bị từ chối đúng mã");
    check(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 200000, 0, mix, NULL) == S_OK, "Initialize theo sự kiện");
    UINT32 size = 0; HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL); REFERENCE_TIME lat = 0;
    check(IAudioClient_GetBufferSize(ac, &size) == S_OK && size >= 960 && size <= 4800, "GetBufferSize");
    check(IAudioClient_Start(ac) == AUDCLNT_E_EVENTHANDLE_NOT_SET, "Start khi chưa có event");
    check(IAudioClient_SetEventHandle(ac, ev) == S_OK && IAudioClient_GetStreamLatency(ac, &lat) == S_OK && lat > 0, "SetEventHandle, GetStreamLatency");
    IAudioRenderClient *wrong = NULL;
    check(IAudioClient_GetService(ac, &IID_IAudioCaptureClient, (void **)&wrong) == AUDCLNT_E_WRONG_ENDPOINT_TYPE, "loa không có IAudioCaptureClient");
    check(IAudioClient_GetService(ac, &IID_IAudioRenderClient, (void **)&rc) == S_OK && IAudioClient_GetService(ac, &IID_IAudioClock, (void **)&ck) == S_OK, "GetService");
    BYTE *p; double ph = 0;
    check(IAudioRenderClient_GetBuffer(rc, size + 1, &p) == AUDCLNT_E_BUFFER_TOO_LARGE, "GetBuffer quá lớn");
    check(IAudioRenderClient_GetBuffer(rc, size, &p) == S_OK && IAudioRenderClient_ReleaseBuffer(rc, size, AUDCLNT_BUFFERFLAGS_SILENT) == S_OK && IAudioClient_GetCurrentPadding(ac, &pad) == S_OK && pad == size, "đệm đầy im lặng trước khi chạy");
    segment("wasapi", 440, 0.25, 0.125);
    UINT64 freq = 0, p0 = 0, p1 = 0; int wakes = 0; UINT32 wrote = 0; BOOL lost = FALSE;
    IAudioClock_GetFrequency(ck, &freq);
    check(IAudioClient_Start(ac) == S_OK && IAudioClient_Start(ac) == AUDCLNT_E_NOT_STOPPED, "Start");
    const double t0 = now_ms(); double t1 = 0;
    while (now_ms() - t0 < 700) {
        if (WaitForSingleObject(ev, 500)) { lost = TRUE; break; }
        wakes++;
        if (wakes == 5) { t1 = now_ms(); IAudioClock_GetPosition(ck, &p0, NULL); }
        IAudioClient_GetCurrentPadding(ac, &pad);
        const UINT32 k = size - pad;
        if (!k || IAudioRenderClient_GetBuffer(rc, k, &p)) continue;
        for (UINT32 i = 0; i < k; i++, ph += TAU * 440 / 48000) { ((float *)p)[2 * i] = 0.25f * (float)sin(ph); ((float *)p)[2 * i + 1] = 0.125f * (float)sin(ph); }
        IAudioRenderClient_ReleaseBuffer(rc, k, 0); wrote += k;
    }
    IAudioClock_GetPosition(ck, &p1, NULL); t1 = now_ms() - t1;
    check(!lost, "event tới đều");
    on_time(wakes, 70, 8, t0, 0.1, "mỗi 10 ms một event");
    on_time((double)(p1 - p0) / (double)freq * 1000, t1, 25, t0, 1, "IAudioClock chạy đúng giờ thật");
    on_time(wrote / 48., 700, 60, t0, 1, "lượng tiếng đã ghi khớp thời gian");
    check(IAudioClient_Stop(ac) == S_OK && IAudioClient_Stop(ac) == S_FALSE && IAudioClient_Reset(ac) == S_OK && IAudioClient_GetCurrentPadding(ac, &pad) == S_OK && !pad, "Stop, Reset");
    IAudioClient3 *a3 = NULL; UINT32 a, b, c, d;
    check(IAudioClient_QueryInterface(ac, &IID_IAudioClient3, (void **)&a3) == S_OK && IAudioClient3_GetSharedModeEnginePeriod(a3, mix, &a, &b, &c, &d) == S_OK && a == 480 && c <= a && d >= a, "IAudioClient3");
    if (a3) IAudioClient3_Release(a3);
    ISimpleAudioVolume *sv = NULL; float g = 0;
    check(IAudioClient_GetService(ac, &IID_ISimpleAudioVolume, (void **)&sv) == S_OK && ISimpleAudioVolume_SetMasterVolume(sv, 0.5f, NULL) == S_OK && ISimpleAudioVolume_GetMasterVolume(sv, &g) == S_OK && g == 0.5f && ISimpleAudioVolume_SetMasterVolume(sv, 1, NULL) == S_OK, "ISimpleAudioVolume");
    if (sv) ISimpleAudioVolume_Release(sv);
    IAudioClock_Release(ck); IAudioRenderClient_Release(rc); check(IAudioClient_Release(ac) == 0, "nhả hết IAudioClient"); IMMDevice_Release(dev); CloseHandle(ev);
    // 44,1 kHz 16 bit một kênh, xin máy đổi hộ
    check(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) == S_OK && IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac) == S_OK, "Activate lần hai"); IMMDevice_Release(dev);
    odd.nChannels = 1; odd.nBlockAlign = 2; odd.nAvgBytesPerSec = 88200;
    if (check(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 5000000, 0, &odd, NULL) == S_OK, "AUTOCONVERTPCM"), IAudioClient_GetService(ac, &IID_IAudioRenderClient, (void **)&rc) == S_OK) {
        segment("wasapi_doi", 990, 0.25, 0.25);
        IAudioRenderClient_GetBuffer(rc, 13230, &p);
        for (int i = 0; i < 13230; i++) ((short *)p)[i] = (short)(8192 * sin(TAU * 990 * i / 44100));
        IAudioRenderClient_ReleaseBuffer(rc, 13230, 0); const double t2 = now_ms(); IAudioClient_Start(ac); Sleep(150); IAudioClient_GetCurrentPadding(ac, &pad); const double el = now_ms() - t2;
        on_time(pad, el < 300 ? 13230 - el * 44.1 : 0, 1500, t2, 44.1, "nguồn 44,1 kHz tiêu thụ đúng nhịp"); Sleep(200); IAudioClient_Stop(ac); IAudioRenderClient_Release(rc);
    }
    IAudioClient_Release(ac);
    // micro câm
    IAudioCaptureClient *cc = NULL; DWORD fl = 0; UINT32 got = 0, total = 0;
    if (check(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eCapture, eConsole, &dev) == S_OK && IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac) == S_OK && IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, mix, NULL) == S_OK
        && IAudioClient_GetService(ac, &IID_IAudioCaptureClient, (void **)&cc) == S_OK, "mở micro"), cc) {
        IAudioClient_Start(ac); const double t3 = now_ms(); Sleep(60);
        while (IAudioCaptureClient_GetNextPacketSize(cc, &got) == S_OK && got) { if (IAudioCaptureClient_GetBuffer(cc, &p, &got, &fl, NULL, NULL)) break; total += got; IAudioCaptureClient_ReleaseBuffer(cc, got); }
        check(total >= 1440 && total <= 9600 + lag_since(t3) * 48 && fl & AUDCLNT_BUFFERFLAGS_SILENT, "micro câm vẫn chạy đúng nhịp");
        IAudioClient_Stop(ac); IAudioCaptureClient_Release(cc); IAudioClient_Release(ac); IMMDevice_Release(dev);
    }
    CoTaskMemFree(mix); IMMDeviceEnumerator_Release(en);
}

// ==== XAudio2 ====
enum { CHUNK = 2205, CHUNKS = 6 };
typedef struct { IXAudio2VoiceCallback cb; IXAudio2SourceVoice *voice; HANDLE done; int starts, ends, loops, streams, passes, made; int order[64], on; UINT64 played_at_end; double ph; short pcm[3][CHUNK]; BOOL feed; } Player;
static void fill_chunk(Player *p) { // nạp khối kế tiếp ngay trong callback, như trình phát nhạc của game
    short *s = p->pcm[p->made % 3];
    for (int i = 0; i < CHUNK; i++, p->ph += TAU * 660 / 22050) s[i] = (short)(16384 * sin(p->ph));
    p->made++;
    XAUDIO2_BUFFER b = { .Flags = p->made == CHUNKS ? XAUDIO2_END_OF_STREAM : 0, .AudioBytes = 2 * CHUNK, .pAudioData = (BYTE *)s, .pContext = (void *)(size_t)p->made };
    IXAudio2SourceVoice_SubmitSourceBuffer(p->voice, &b, NULL);
}
static void note(Player *p, int k) { if (p->on < 64) p->order[p->on++] = k; }
static void WINAPI on_pass(IXAudio2VoiceCallback *t, UINT32 need) { (void)need; ((Player *)t)->passes++; }
static void WINAPI on_pass_end(IXAudio2VoiceCallback *t) { (void)t; }
static void WINAPI on_stream_end(IXAudio2VoiceCallback *t) { Player *p = (Player *)t; p->streams++; note(p, 3); SetEvent(p->done); }
static void WINAPI on_start(IXAudio2VoiceCallback *t, void *x) { Player *p = (Player *)t; (void)x; p->starts++; note(p, 1); }
static void WINAPI on_end(IXAudio2VoiceCallback *t, void *x) { Player *p = (Player *)t; p->ends++; note(p, 2); if (p->feed && p->made < CHUNKS) fill_chunk(p); if (!p->feed && x == (void *)7) SetEvent(p->done); }
static void WINAPI on_loop(IXAudio2VoiceCallback *t, void *x) { (void)x; ((Player *)t)->loops++; }
static void WINAPI on_error(IXAudio2VoiceCallback *t, void *x, HRESULT hr) { (void)t; (void)x; (void)hr; }
static IXAudio2VoiceCallbackVtbl player_vtbl = { on_pass, on_pass_end, on_stream_end, on_start, on_end, on_loop, on_error };
static Player player;

static void test_xaudio2(void) {
    HMODULE m = LoadLibraryA("xaudio2_9.dll");
    HRESULT (WINAPI *create)(IXAudio2 **, UINT32, UINT32) = m ? (void *)GetProcAddress(m, "XAudio2Create") : NULL;
    HRESULT (WINAPI *meter)(IUnknown **) = m ? (void *)GetProcAddress(m, "CreateAudioVolumeMeter") : NULL, (WINAPI *reverb)(IUnknown **) = m ? (void *)GetProcAddress(m, "CreateAudioReverb") : NULL;
    IXAudio2 *xa = NULL; IXAudio2MasteringVoice *mv = NULL; IXAudio2SubmixVoice *sub = NULL; IXAudio2SourceVoice *sv = NULL;
    check(create && create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR) == S_OK, "XAudio2Create");
    if (!xa) return;
    const WAVEFORMATEX mono = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
    check(IXAudio2_CreateSourceVoice(xa, &sv, &mono, 0, 2, NULL, NULL, NULL) == XAUDIO2_E_INVALID_CALL, "chưa có giọng chính thì không tạo được nguồn");
    check(IXAudio2_CreateMasteringVoice(xa, &mv, 0, 0, 0, NULL, NULL, AudioCategory_GameEffects) == S_OK, "CreateMasteringVoice");
    XAUDIO2_VOICE_DETAILS vd; IXAudio2MasteringVoice_GetVoiceDetails(mv, &vd);
    check(vd.InputChannels == 2 && vd.InputSampleRate == 48000, "giọng chính 48 kHz hai kênh");
    IUnknown *fx = NULL;
    check(meter && meter(&fx) == S_OK, "CreateAudioVolumeMeter");
    XAUDIO2_EFFECT_DESCRIPTOR ed = { fx, TRUE, 2 }; XAUDIO2_EFFECT_CHAIN chain = { 1, &ed };
    check(IXAudio2_CreateSubmixVoice(xa, &sub, 2, 44100, 0, 0, NULL, &chain) == S_OK, "submix 44,1 kHz có đo mức");
    if (fx) IUnknown_Release(fx);
    XAUDIO2_SEND_DESCRIPTOR sd = { 0, (IXAudio2Voice *)sub }; XAUDIO2_VOICE_SENDS sends = { 1, &sd };
    player.cb.lpVtbl = &player_vtbl; player.done = CreateEventA(NULL, FALSE, FALSE, NULL); player.feed = TRUE;
    check(IXAudio2_CreateSourceVoice(xa, &sv, &mono, 0, 4, &player.cb, &sends, NULL) == S_OK, "CreateSourceVoice");
    player.voice = sv;
    const float matrix[2] = { 0.5f, 0.25f };
    check(IXAudio2SourceVoice_SetOutputMatrix(sv, NULL, 1, 2, matrix, XAUDIO2_COMMIT_NOW) == S_OK, "SetOutputMatrix");
    fill_chunk(&player); fill_chunk(&player);
    segment("xaudio2", 660, 0.25, 0.125);
    XAUDIO2_VOICE_STATE st; double t = now_ms();
    IXAudio2SourceVoice_Start(sv, 0, 5);
    Sleep(40); IXAudio2SourceVoice_GetState(sv, &st, 0);
    check(st.SamplesPlayed == 0 && st.BuffersQueued == 2, "Start trong nhóm thao tác thì chờ CommitChanges");
    IXAudio2_CommitChanges(xa, 5);
    const double tc = now_ms(); double el = 0; do { Sleep(10); IXAudio2SourceVoice_GetState(sv, &st, 0); el = now_ms() - tc; } while (st.SamplesPlayed < 22050 / 4 && el < 5000); // chờ theo số mẫu đã phát, không theo đồng hồ
    float peak[2] = { 0 }, rms[2] = { 0 }; Levels lv = { peak, rms, 2 };
    check(IXAudio2SubmixVoice_GetEffectParameters(sub, 0, &lv, sizeof(lv)) == S_OK, "đọc máy đo mức");
    near_to(peak[0], 0.25, 0.02, "đỉnh kênh trái ở submix"); near_to(peak[1], 0.125, 0.01, "đỉnh kênh phải ở submix");
    on_time((double)st.SamplesPlayed, el * 22.05, 1800, tc, 22.05, "SamplesPlayed theo đúng giờ");
    check(WaitForSingleObject(player.done, 3000) == WAIT_OBJECT_0, "OnStreamEnd tới");
    on_time(now_ms() - t, 40 + CHUNKS * 100, 80, t, 1, "sáu khối 100 ms phát hết đúng lúc");
    check(player.starts == CHUNKS && player.ends == CHUNKS && player.streams == 1, "đủ OnBufferStart, OnBufferEnd");
    BOOL ordered = player.on == 2 * CHUNKS + 1 && player.order[2 * CHUNKS] == 3;
    for (int i = 0; i < 2 * CHUNKS && ordered; i++) ordered = player.order[i] == 1 + i % 2;
    check(ordered, "callback đúng thứ tự");
    IXAudio2SourceVoice_GetState(sv, &st, 0);
    check(st.BuffersQueued == 0 && st.SamplesPlayed == 0, "hết luồng thì SamplesPlayed về 0");

    // lặp, đổi tốc độ
    static short tone[2205]; // 100 ms, đúng 88 chu kỳ của 880 Hz
    for (int i = 0; i < 2205; i++) tone[i] = (short)(16384 * sin(TAU * 880 * i / 22050));
    player.feed = FALSE;
    XAUDIO2_BUFFER b = { .AudioBytes = sizeof(tone), .pAudioData = (BYTE *)tone, .LoopCount = 5, .pContext = (void *)7 };
    IXAudio2SourceVoice_SetFrequencyRatio(sv, 1.5f, XAUDIO2_COMMIT_NOW);
    segment("xaudio2_lap", 1320, 0.25, 0.125);
    t = now_ms();
    check(IXAudio2SourceVoice_SubmitSourceBuffer(sv, &b, NULL) == S_OK, "khối lặp 5 lần");
    check(WaitForSingleObject(player.done, 3000) == WAIT_OBJECT_0 && player.loops == 5, "OnLoopEnd năm lần");
    on_time(now_ms() - t, 400, 60, t, 1, "tỉ lệ 1,5 thì sáu lượt 100 ms còn 400 ms");
    b.LoopCount = 0; b.LoopBegin = 5;
    check(IXAudio2SourceVoice_SubmitSourceBuffer(sv, &b, NULL) == XAUDIO2_E_INVALID_CALL, "khối có điểm lặp mà không lặp thì bị từ chối");

    // MS ADPCM: khối đầu đề hằng số giải ra đúng hằng số đó
    struct { WAVEFORMATEX w; WORD block, n; short coef[14]; } ad = { { WAVE_FORMAT_ADPCM, 1, 22050, 11155, 256, 4, 32 }, 500, 7, { 256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232 } };
    static BYTE raw[2560]; IXAudio2SourceVoice *av = NULL;
    for (int i = 0; i < 10; i++) { BYTE *h = raw + 256 * i; h[0] = 0; h[1] = 16; h[3] = 0; h[4] = 0x20; h[5] = 0; h[6] = 0x20; }
    XAUDIO2_BUFFER ab = { .Flags = XAUDIO2_END_OF_STREAM, .AudioBytes = sizeof(raw), .pAudioData = raw };
    check(IXAudio2_CreateSourceVoice(xa, &av, &ad.w, 0, 2, NULL, &sends, NULL) == S_OK && IXAudio2SourceVoice_SubmitSourceBuffer(av, &ab, NULL) == S_OK, "giọng MS ADPCM");
    if (av) {
        segment("adpcm", 0, 0, 0); // chỉ là một mức không đổi
        IXAudio2SourceVoice_Start(av, 0, 0);
        for (int k = 0; k < 100; k++) { Sleep(10); IXAudio2SubmixVoice_GetEffectParameters(sub, 0, &lv, sizeof(lv)); if (fabs(rms[0] - 0.25) <= 0.01) break; } // tiếng chỉ dài 226 ms
        near_to(rms[0], 0.25, 0.01, "giải mã ADPCM đúng mức"); // 0x2000 = 0,25
        IXAudio2SourceVoice_DestroyVoice(av);
    }
    WAVEFORMATEX wma = { 0x161, 2, 44100, 16000, 2230, 16, 0 };
    av = NULL; check(IXAudio2_CreateSourceVoice(xa, &av, &wma, 0, 2, NULL, NULL, NULL) == S_OK && av, "giọng xWMA tạo được"); if (av) IXAudio2SourceVoice_DestroyVoice(av);

    // vọng: đuôi còn sau khi nguồn đã hết
    fx = NULL;
    check(reverb && reverb(&fx) == S_OK, "CreateAudioReverb");
    ed.pEffect = fx;
    check(IXAudio2SourceVoice_SetEffectChain(sv, &chain) == S_OK, "SetEffectChain gắn vọng, một kênh thành hai");
    b.LoopBegin = 0; b.pContext = NULL; IXAudio2SourceVoice_SetFrequencyRatio(sv, 1, 0);
    segment("vong", 880, 0, 0);
    IXAudio2SourceVoice_SubmitSourceBuffer(sv, &b, NULL);
    for (int k = 0; k < 200; k++) { Sleep(10); IXAudio2SourceVoice_GetState(sv, &st, 0); if (!st.BuffersQueued) break; }
    Sleep(20); IXAudio2SubmixVoice_GetEffectParameters(sub, 0, &lv, sizeof(lv));
    check(!st.BuffersQueued && rms[0] > 0.0005f && rms[0] < 0.5f, "tiếng đã hết mà vọng còn");
    if (fx) IUnknown_Release(fx);
    IXAudio2SourceVoice_DestroyVoice(sv); IXAudio2SubmixVoice_DestroyVoice(sub); IXAudio2MasteringVoice_DestroyVoice(mv);
    check(IXAudio2_Release(xa) == 0, "nhả IXAudio2");

    // bản 2.7 đi qua CoCreateInstance
    IXAudio27 *old = NULL; UINT32 n = 0;
    check(CoCreateInstance(&CLSID_XAudio27, NULL, CLSCTX_INPROC_SERVER, &IID_IXAudio27, (void **)&old) == S_OK && IXAudio27_Initialize(old, 0, 1) == S_OK && IXAudio27_GetDeviceCount(old, &n) == S_OK && n == 1, "XAudio2 2.7");
    if (old) { IXAudio2MasteringVoice *v27 = NULL; check(IXAudio27_CreateMasteringVoice(old, &v27, 2, 44100, 0, 0, NULL) == S_OK, "giọng chính 44,1 kHz của bản 2.7"); IXAudio27_Release(old); }
}

// ==== X3DAudio ====
static void test_x3d(void) {
    HMODULE m = LoadLibraryA("x3daudio1_7.dll");
    void (WINAPI *init)(UINT32, float, BYTE *) = m ? (void *)GetProcAddress(m, "X3DAudioInitialize") : NULL; void (WINAPI *calc)(const BYTE *, const void *, const void *, UINT32, void *) = m ? (void *)GetProcAddress(m, "X3DAudioCalculate") : NULL;
    check(init && calc, "x3daudio1_7");
    if (!init || !calc) return;
#pragma pack(push, 1)
    struct { float front[3], top[3], pos[3], vel[3]; void *cone; } ear = { { 0, 0, 1 }, { 0, 1, 0 }, { 0 }, { 0 }, NULL };
    struct { void *cone; float front[3], top[3], pos[3], vel[3], radius, angle; UINT32 ch; float ch_radius; float *az; void *volume, *lfe, *lpf, *lpf_rev, *rev; float scale, doppler; } src = { .front = { 0, 0, -1 }, .top = { 0, 1, 0 }, .pos = { 4, 0, 0 }, .ch = 1, .scale = 1, .doppler = 1 };
    struct { float *matrix, *delay; UINT32 src, dst; float lpf, lpf_rev, rev, doppler, angle, distance, ve, vl; } dsp; 
#pragma pack(pop)
    float mx[2] = { 0 }; BYTE h[20];
    memset(&dsp, 0, sizeof(dsp)); dsp.matrix = mx; dsp.src = 1; dsp.dst = 2;
    init(3, 340, h);
    calc(h, &ear, &src, 1 | 32, &dsp);
    near_to(mx[1], 0.25, 0.01, "nguồn bên phải cách 4 đơn vị: loa phải 1/4"); near_to(mx[0], 0, 0.001, "loa trái im"); near_to(dsp.distance, 4, 0.001, "khoảng cách");
    src.pos[0] = 0; src.pos[2] = 1; src.vel[2] = -34;
    calc(h, &ear, &src, 1 | 32, &dsp);
    near_to(mx[0], 0.707, 0.01, "nguồn chính diện chia đều"); near_to(mx[1], 0.707, 0.01, "nguồn chính diện chia đều (phải)"); near_to(dsp.doppler, 340. / 306, 0.01, "nguồn lại gần thì cao tiếng lên");
}

// ==== DirectSound ====
static int listed;
static BOOL CALLBACK on_device(LPGUID g, LPCSTR name, LPCSTR mod, LPVOID x) { (void)mod; (void)x; listed += name[0] != 0; if (!listed && g) listed = -9; return TRUE; }
static void test_dsound(void) {
    IDirectSound8 *ds = NULL; IDirectSoundBuffer *pr = NULL, *b = NULL, *dup = NULL; IDirectSoundNotify *nt = NULL;
    check(DirectSoundEnumerateA(on_device, NULL) == DS_OK && listed == 2, "DirectSoundEnumerate");
    check(DirectSoundCreate8(NULL, &ds, NULL) == DS_OK, "DirectSoundCreate8");
    if (!ds) return;
    check(IDirectSound8_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY) == DS_OK, "SetCooperativeLevel");
    DSBUFFERDESC pd = { .dwSize = sizeof(pd), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 }; IDirectSound3DListener *ear = NULL;
    check(IDirectSound8_CreateSoundBuffer(ds, &pd, &pr, NULL) == DS_OK && IDirectSoundBuffer_SetFormat(pr, &f) == DS_OK && IDirectSoundBuffer_QueryInterface(pr, &IID_IDirectSound3DListener, (void **)&ear) == DS_OK, "bộ đệm chính");
    enum { FRAMES = 11025 }; // 250 ms, 220 chu kỳ của 880 Hz
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GETCURRENTPOSITION2, .dwBufferBytes = FRAMES * 4, .lpwfxFormat = &f };
    check(IDirectSound8_CreateSoundBuffer(ds, &d, &b, NULL) == DS_OK, "CreateSoundBuffer");
    if (!b) return;
    void *p1, *p2; DWORD n1, n2, st, play = 0, write = 0;
    check(IDirectSoundBuffer_Lock(b, FRAMES * 4 - 400, 1000, &p1, &n1, &p2, &n2, 0) == DS_OK && n1 == 400 && n2 == 600 && p2, "Lock có vòng");
    IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2);
    check(IDirectSoundBuffer_Lock(b, 0, 0, &p1, &n1, &p2, &n2, DSBLOCK_ENTIREBUFFER) == DS_OK && n1 == FRAMES * 4, "Lock cả bộ đệm");
    for (int i = 0; i < FRAMES; i++) ((short *)p1)[2 * i] = ((short *)p1)[2 * i + 1] = (short)(16384 * sin(TAU * 880 * i / 44100));
    IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2);
    HANDLE half = CreateEventA(NULL, FALSE, FALSE, NULL), stop = CreateEventA(NULL, FALSE, FALSE, NULL);
    DSBPOSITIONNOTIFY pn[2] = { { FRAMES * 2, half }, { DSBPN_OFFSETSTOP, stop } };
    check(IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSoundNotify, (void **)&nt) == DS_OK && IDirectSoundNotify_SetNotificationPositions(nt, 2, pn) == DS_OK, "SetNotificationPositions");
    if (nt) IDirectSoundNotify_Release(nt);
    check(IDirectSoundBuffer_SetVolume(b, -602) == DS_OK && IDirectSoundBuffer_SetPan(b, -602) == DS_OK && IDirectSoundBuffer_SetVolume(b, 1) != DS_OK, "SetVolume, SetPan");
    segment("dsound", 880, 0.25, 0.125);
    double t = now_ms();
    check(IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING) == DS_OK && IDirectSoundBuffer_GetStatus(b, &st) == DS_OK && st == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING), "Play lặp");
    int bad = 0, back = 0, hits = 0; double going = 0; DWORD last = 0;
    while (now_ms() - t < 600) {
        IDirectSoundBuffer_GetCurrentPosition(b, &play, &write);
        const DWORD lead = (write + FRAMES * 4 - play) % (FRAMES * 4), step = (play + FRAMES * 4 - last) % (FRAMES * 4);
        if (!lead || lead > 176 * 80) bad++; // con trỏ ghi đi trước, không quá 80 ms
        if (step > FRAMES * 2) back++; else going += step;
        last = play;
        if (WaitForSingleObject(half, 5) == WAIT_OBJECT_0) hits++;
    }
    check(!bad, "con trỏ ghi luôn đi trước con trỏ phát"); check(!back, "con trỏ phát không lùi");
    on_time(going / 176.4, 600, 45, t, 1, "con trỏ phát chạy đúng giờ thật"); check(hits == 2 || hits == 3, "báo khi qua mốc giữa");
    check(IDirectSoundBuffer_Stop(b) == DS_OK && WaitForSingleObject(stop, 200) == WAIT_OBJECT_0, "Stop báo mốc dừng");
    check(IDirectSoundBuffer_SetFrequency(b, 88200) == DS_OK && IDirectSoundBuffer_SetCurrentPosition(b, 0) == DS_OK, "SetFrequency");
    segment("dsound_nhanh", 1760, 0.25, 0.125);
    t = now_ms(); IDirectSoundBuffer_Play(b, 0, 0, 0);
    check(WaitForSingleObject(stop, 1000) == WAIT_OBJECT_0, "phát một lượt rồi tự dừng"); on_time(now_ms() - t, 125, 40, t, 1, "nhanh gấp đôi");
    IDirectSoundBuffer_GetStatus(b, &st); check(!st, "GetStatus sau khi dừng");
    check(IDirectSound8_DuplicateSoundBuffer(ds, b, &dup) == DS_OK, "DuplicateSoundBuffer");
    if (dup) IDirectSoundBuffer_Release(dup);
    f.nChannels = 1; f.nBlockAlign = 2; f.nAvgBytesPerSec = 88200; d.dwFlags = DSBCAPS_CTRL3D; d.dwBufferBytes = 8820;
    IDirectSoundBuffer *b3 = NULL; IDirectSound3DBuffer *s3 = NULL; D3DVECTOR v = { 0 };
    check(IDirectSound8_CreateSoundBuffer(ds, &d, &b3, NULL) == DS_OK && IDirectSoundBuffer_QueryInterface(b3, &IID_IDirectSound3DBuffer, (void **)&s3) == DS_OK && IDirectSound3DBuffer_SetPosition(s3, 1, 2, 3, DS3D_DEFERRED) == DS_OK
        && ear && IDirectSound3DBuffer_GetPosition(s3, &v) == DS_OK && v.x == 0 && IDirectSound3DListener_CommitDeferredSettings(ear) == DS_OK && IDirectSound3DBuffer_GetPosition(s3, &v) == DS_OK && v.x == 1 && v.z == 3, "bộ đệm 3D, đặt sau rồi Commit");
    if (s3) IDirectSound3DBuffer_Release(s3);
    if (b3) IDirectSoundBuffer_Release(b3);
    if (ear) IDirectSound3DListener_Release(ear);
    check(IDirectSoundBuffer_Release(b) == 0, "nhả bộ đệm"); IDirectSoundBuffer_Release(pr); check(IDirectSound8_Release(ds) == 0, "nhả IDirectSound8");
    check(CoCreateInstance(&CLSID_DirectSound8, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectSound8, (void **)&ds) == S_OK && IDirectSound8_Initialize(ds, NULL) == DS_OK, "DirectSound qua CoCreateInstance");
    if (ds) IDirectSound8_Release(ds);
}

// ==== waveOut, PlaySound ====
static void test_wave(void) {
    static short pcm[4][4410]; WAVEHDR hd[4] = { 0 }; HWAVEOUT wo = NULL; HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
    const WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 44100, 88200, 2, 16, 0 };
    for (int i = 0; i < 4 * 4410; i++) pcm[i / 4410][i % 4410] = (short)(8192 * sin(TAU * 550 * i / 44100));
    segment("waveout", 550, 0.25, 0.25);
    BOOL ok = waveOutOpen(&wo, WAVE_MAPPER, &f, (DWORD_PTR)e, 0, CALLBACK_EVENT) == MMSYSERR_NOERROR;
    const double t = now_ms();
    for (int i = 0; i < 4 && ok; i++) { hd[i].lpData = (char *)pcm[i]; hd[i].dwBufferLength = sizeof(pcm[i]); ok = !waveOutPrepareHeader(wo, &hd[i], sizeof(WAVEHDR)) && !waveOutWrite(wo, &hd[i], sizeof(WAVEHDR)); }
    while (ok && !(hd[3].dwFlags & WHDR_DONE) && now_ms() - t < 2000) WaitForSingleObject(e, 100);
    check(ok, "waveOutWrite bốn khối"); on_time(now_ms() - t, 400, 60, t, 1, "bốn khối 100 ms xong đúng giờ");
    MMTIME mt = { .wType = TIME_BYTES };
    check(wo && !waveOutGetPosition(wo, &mt, sizeof(mt)) && mt.wType == TIME_BYTES, "waveOutGetPosition"); near_to(mt.u.cb, 35280, 1800, "vị trí tính bằng byte");
    for (int i = 0; i < 4 && wo; i++) waveOutUnprepareHeader(wo, &hd[i], sizeof(WAVEHDR));
    check(wo && waveOutClose(wo) == MMSYSERR_NOERROR, "waveOutClose");
    static struct { char riff[4]; DWORD size; char wave[8]; DWORD n; WAVEFORMATEX f; } __attribute__((packed)) h = { "RIFF", 0, { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' }, 18, { 0 } }; static BYTE file[sizeof(h) + 8 + 17640];
    DWORD bytes = 17640; h.size = sizeof(file) - 8; h.f = f; memcpy(file, &h, sizeof(h)); memcpy(file + sizeof(h), "data", 4); memcpy(file + sizeof(h) + 4, &bytes, 4); memcpy(file + sizeof(h) + 8, pcm, bytes);
    segment("playsound", 550, 0.25, 0.25);
    double t2 = now_ms();
    check(PlaySoundA((LPCSTR)file, NULL, SND_MEMORY | SND_SYNC), "PlaySound từ bộ nhớ"); on_time(now_ms() - t2, 200, 45, t2, 1, "SND_SYNC chờ hết tiếng");
    t2 = now_ms();
    check(PlaySoundA((LPCSTR)file, NULL, SND_MEMORY | SND_ASYNC) && now_ms() - t2 < 60 + lag_since(t2) * 1.5 && PlaySoundA(NULL, NULL, 0), "SND_ASYNC về ngay, NULL thì tắt");
    check(!PlaySoundA("khong-co-tep-nay.wav", NULL, SND_FILENAME | SND_NODEFAULT | SND_SYNC), "không có tệp thì báo sai");
}

// ==== ActivateAudioInterfaceAsync ====
typedef struct { IActivateAudioInterfaceCompletionHandler h; HANDLE done; HRESULT hr; IUnknown *got; } Handler;
static HRESULT WINAPI h_qi(IActivateAudioInterfaceCompletionHandler *t, REFIID r, void **o) { (void)r; *o = t; return S_OK; }
static ULONG WINAPI h_ref(IActivateAudioInterfaceCompletionHandler *t) { (void)t; return 1; }
static HRESULT WINAPI h_done(IActivateAudioInterfaceCompletionHandler *t, IActivateAudioInterfaceAsyncOperation *op) { Handler *h = (Handler *)t; IActivateAudioInterfaceAsyncOperation_GetActivateResult(op, &h->hr, &h->got); SetEvent(h->done); return S_OK; }
static void test_activate(void) {
    static IActivateAudioInterfaceCompletionHandlerVtbl vt = { h_qi, h_ref, h_ref, h_done }; static Handler h; IActivateAudioInterfaceAsyncOperation *op = NULL;
    HMODULE m = LoadLibraryA("mmdevapi.dll"); HRESULT (WINAPI *act)(LPCWSTR, REFIID, PROPVARIANT *, void *, void **) = m ? (void *)GetProcAddress(m, "ActivateAudioInterfaceAsync") : NULL;
    h.h.lpVtbl = &vt; h.done = CreateEventA(NULL, FALSE, FALSE, NULL); h.hr = E_FAIL;
    check(act && act(L"{e6327cad-dcec-4949-ae8a-991e976a79d2}", &IID_IAudioClient, NULL, &h.h, (void **)&op) == S_OK && WaitForSingleObject(h.done, 1000) == WAIT_OBJECT_0 && h.hr == S_OK && h.got, "ActivateAudioInterfaceAsync");
    if (h.got) IUnknown_Release(h.got);
    if (op) IActivateAudioInterfaceAsyncOperation_Release(op);
}

// ==== hiệu ứng rời: XAPOFX và FXReverb, gọi thẳng IXAPO ====
typedef struct { const WAVEFORMATEX *fmt; UINT32 max; } XLock; typedef struct { void *p; UINT32 flags, frames; } XProc; // XAPO_LOCKFORPROCESS_PARAMETERS, XAPO_PROCESS_BUFFER_PARAMETERS
typedef struct Apo { struct ApoVt { HRESULT (WINAPI *qi)(struct Apo *, REFIID, void **); ULONG (WINAPI *add)(struct Apo *), (WINAPI *rel)(struct Apo *); HRESULT (WINAPI *props)(struct Apo *, void **), (WINAPI *in_ok)(struct Apo *, const WAVEFORMATEX *, const WAVEFORMATEX *, WAVEFORMATEX **), (WINAPI *out_ok)(struct Apo *, const WAVEFORMATEX *, const WAVEFORMATEX *, WAVEFORMATEX **), (WINAPI *init)(struct Apo *, const void *, UINT32); void (WINAPI *reset)(struct Apo *); HRESULT (WINAPI *lock)(struct Apo *, UINT32, const XLock *, UINT32, const XLock *); void (WINAPI *unlock)(struct Apo *), (WINAPI *run)(struct Apo *, UINT32, const XProc *, UINT32, XProc *, BOOL); } *v; } Apo;
typedef struct ApoP { struct { HRESULT (WINAPI *qi)(struct ApoP *, REFIID, void **); ULONG (WINAPI *add)(struct ApoP *), (WINAPI *rel)(struct ApoP *); void (WINAPI *set)(struct ApoP *, const void *, UINT32), (WINAPI *get)(struct ApoP *, void *, UINT32); } *v; } ApoP;
static float fx_in[48000 * 2], fx_out[48000 * 2];
static double fx_gain(Apo *a, double hz, double amp, double *peak) { // độ lớn ra so với vào ở nửa giây sau, khi đã ổn định
    for (int i = 0; i < 48000; i++) fx_in[i * 2] = fx_in[i * 2 + 1] = (float)(amp * sin(2 * 3.14159265358979 * hz * i / 48000));
    for (int at = 0; at < 48000; at += 480) { XProc i = { fx_in + at * 2, 2, 480 }, o = { fx_out + at * 2, 0, 480 }; a->v->run(a, 1, &i, 1, &o, TRUE); }
    double s = 0, t = 0, p = 0; for (int i = 48000; i < 96000; i++) { s += (double)fx_in[i] * fx_in[i]; t += (double)fx_out[i] * fx_out[i]; if (fabs(fx_out[i]) > p) p = fabs(fx_out[i]); } if (peak) *peak = p; return sqrt(t / s);
}
static void test_effects(void) {
    static const GUID EQ = { 0xf5e01117, 0xd6c4, 0x485a, { 0xa3, 0xf5, 0x69, 0x51, 0x96, 0xf3, 0xdb, 0xfa } }, LIM = { 0xc4137916, 0x2be1, 0x46fd, { 0x85, 0x99, 0x44, 0x15, 0x36, 0xf4, 0x98, 0x56 } }, REV = { 0x7d9aca56, 0xcb68, 0x4807, { 0xb6, 0x32, 0xb1, 0x37, 0x35, 0x2e, 0x85, 0x96 } }, PARAM = { 0x26d95c66, 0x80f2, 0x499a, { 0xad, 0x54, 0x5a, 0xe7, 0xf0, 0x1c, 0x6d, 0x98 } };
    HMODULE m = LoadLibraryA("xaudio2_9.dll"); HRESULT (WINAPI *make)(REFCLSID, Apo **, const void *, UINT32) = m ? (void *)GetProcAddress(m, "CreateFX") : NULL; Apo *a = NULL; ApoP *p = NULL; const WAVEFORMATEX f = { WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 384000, 8, 32, 0 }; const XLock l = { &f, 480 }; double pk;
    check(make && make(&GUID_NULL, &a, NULL, 0) == E_OUTOFMEMORY, "CreateFX: CLSID lạ"); if (!make) return;
    check(make(&EQ, &a, NULL, 0) == S_OK && a->v->in_ok(a, &f, &f, NULL) == S_OK && a->v->lock(a, 1, &l, 1, &l) == S_OK && a->v->qi(a, &PARAM, (void **)&p) == S_OK, "FXEQ"); if (!a || !p) return;
    near_to(fx_gain(a, 1000, 0.1, NULL), 1, 1e-6, "FXEQ mặc định không đổi tiếng"); float e[12] = { 100, 1, 1, 1000, 1, 1, 4000, 0.25f, 1, 12000, 1, 1 }; p->v->set(p, e, sizeof e);
    p->v->set(p, (float[12]){ 100, 1, 1, 1000, 4, 1, 4000, 1, 1, 12000, 1, 1 }, 48); near_to(fx_gain(a, 1000, 0.1, NULL), 4, 0.02, "FXEQ nâng 12 dB ở 1000 Hz"); p->v->set(p, e, sizeof e); /* hai dải kề nhau chồng lên nhau nên đo từng dải */ near_to(fx_gain(a, 4000, 0.1, NULL), 0.25, 0.02, "FXEQ hạ 12 dB ở 4000 Hz"); near_to(fx_gain(a, 60, 0.1, NULL), 1, 0.05, "FXEQ không đụng tới 60 Hz"); float back[12]; p->v->get(p, back, sizeof back); check(!memcmp(back, e, sizeof e), "FXEQ GetParameters"); p->v->rel(p); a->v->unlock(a); check(!a->v->rel(a), "FXEQ trả hết");
    check(make(&LIM, &a, NULL, 0) == S_OK && a->v->lock(a, 1, &l, 1, &l) == S_OK && a->v->qi(a, &PARAM, (void **)&p) == S_OK, "FXMasteringLimiter"); near_to(fx_gain(a, 500, 0.5, NULL), 1, 1e-4, "nén đỉnh: tiếng nhỏ giữ nguyên"); fx_gain(a, 500, 3, &pk); check(pk <= 1.0001 && pk > 0.9, "nén đỉnh: tiếng to bị chặn ở 1"); p->v->rel(p); a->v->rel(a);
    check(make(&REV, &a, NULL, 0) == S_OK && a->v->lock(a, 1, &l, 1, &l) == S_OK, "FXReverb"); memset(fx_in, 0, sizeof fx_in); fx_in[0] = fx_in[1] = 1; for (int at = 0; at < 48000; at += 480) { XProc i = { fx_in + at * 2, 2, 480 }, o = { fx_out + at * 2, 0, 480 }; a->v->run(a, 1, &i, 1, &o, TRUE); }
    double e1 = 0, e2 = 0, e3 = 0; for (int i = 200; i < 96000; i++) { const double v = fx_out[i] * fx_out[i]; if (i < 19200) e1 += v; else if (i < 48000) e2 += v; else e3 += v; } check(e1 > 1e-5 && e2 > 1e-9 && e2 < e1 && e3 < e2, "FXReverb: có đuôi vọng và tắt dần"); a->v->rel(a);
}

// ==== thu lại tiếng đang phát ====
static void test_loopback(void) {
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; IAudioClient *ac = NULL; IAudioCaptureClient *cc = NULL; WAVEFORMATEX *f = NULL; UINT32 n; DWORD fl; BYTE *p; static short wav[48000]; static WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 }; WAVEHDR h = { (LPSTR)wav, sizeof wav, 0, 0, 0, 0, 0, 0 }; HWAVEOUT wo = NULL; double hit = 0, all = 0; UINT32 got = 0;
    check(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en) == S_OK && IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) == S_OK && IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac) == S_OK && IAudioClient_GetMixFormat(ac, &f) == S_OK && IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000, 0, f, NULL) == S_OK && IAudioClient_GetService(ac, &IID_IAudioCaptureClient, (void **)&cc) == S_OK, "loopback: mở"); if (!cc) return;
    for (int i = 0; i < 48000; i++) wav[i] = (short)lrint(6000 * sin(2 * 3.14159265358979 * 1500 * i / 48000)); segment("loopback", 1500, 6000 / 32768., 6000 / 32768.); IAudioClient_Start(ac); waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, 0); waveOutPrepareHeader(wo, &h, sizeof h); waveOutWrite(wo, &h, sizeof h);
    double s1 = 0, c1 = 0; for (int k = 0; k < 80; k++) { Sleep(10); while (IAudioCaptureClient_GetNextPacketSize(cc, &n) == S_OK && n) { if (IAudioCaptureClient_GetBuffer(cc, &p, &n, &fl, NULL, NULL) != S_OK) break; const float *x = (const float *)p; for (UINT32 i = 0; i < n && !(fl & AUDCLNT_BUFFERFLAGS_SILENT); i++, got++) { const double w = 2 * 3.14159265358979 * 1500 * got / 48000; s1 += x[i * 2] * sin(w); c1 += x[i * 2] * cos(w); all += x[i * 2] * x[i * 2]; } IAudioCaptureClient_ReleaseBuffer(cc, n); } }
    hit = got ? 2 * (s1 * s1 + c1 * c1) / got : 0; check(got > 20000 && all > 0 && hit / all > 0.9, "loopback: thu đúng tiếng 1500 Hz đang phát"); if (!(all > 0 && hit / all > 0.9)) printf("      %u khung, tỉ lệ %g\n", got, all > 0 ? hit / all : 0);
    waveOutReset(wo); waveOutUnprepareHeader(wo, &h, sizeof h); waveOutClose(wo); IAudioClient_Stop(ac); IAudioCaptureClient_Release(cc); IAudioClient_Release(ac); IMMDevice_Release(dev); IMMDeviceEnumerator_Release(en); CoTaskMemFree(f);
}

int main(void) {
    SetConsoleOutputCP(CP_UTF8);
    HANDLE lw = CreateThread(NULL, 0, lag_watch, NULL, 0, NULL); SetThreadPriority(lw, THREAD_PRIORITY_NORMAL);
    HMODULE av = LoadLibraryA("avrt.dll"); HANDLE (WINAPI *mm)(LPCSTR, LPDWORD) = av ? (void *)GetProcAddress(av, "AvSetMmThreadCharacteristicsA") : NULL; BOOL (WINAPI *undo)(HANDLE) = av ? (void *)GetProcAddress(av, "AvRevertMmThreadCharacteristics") : NULL; DWORD task = 0;
    HANDLE raised = mm ? mm("Pro Audio", &task) : NULL;
    check(raised && undo && undo(raised), "avrt");
    check(SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)), "CoInitializeEx");
    test_x3d(); test_wasapi(); test_xaudio2(); test_dsound(); test_wave(); test_activate(); test_effects(); Sleep(200); test_loopback();
    Sleep(100);
    CoUninitialize();
    printf("%d mục, %d sai\n", checks, fails);
    return fails;
}
