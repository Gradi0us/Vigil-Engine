// Phép thử Media Foundation: đọc phim và nhạc như một game làm. Tham số: tệp phim (có hình H.264, tiếng AAC). Không có tham số: chỉ thử đối tượng.
#include <initguid.h>
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mftransform.h>
#include <mmreg.h>
#include <dshow.h>
#include <d3d9.h>
#include <vmr9.h>
#include <math.h>
#include <stdio.h>
static int bad;
#define CHECK(x) do { if (!(x)) { printf("hong dong %d: %s\n", __LINE__, #x); bad++; } } while (0)
static unsigned long long fnv(const BYTE *p, size_t n, unsigned long long h) { for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
struct Reader : IMFSourceReaderCallback {
    LONG ref = 1; HANDLE ev = CreateEventA(0, 0, 0, 0); int video = 0, audio = 0; bool end = false; IMFSourceReader *rd = nullptr; LONGLONG last = -1; bool mono = true;
    STDMETHODIMP QueryInterface(REFIID r, void **o) { if (r == IID_IUnknown || r == __uuidof(IMFSourceReaderCallback)) { *o = this; AddRef(); return S_OK; } *o = 0; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&ref); }
    STDMETHODIMP_(ULONG) Release() { return InterlockedDecrement(&ref); }
    STDMETHODIMP OnReadSample(HRESULT hr, DWORD, DWORD flags, LONGLONG ts, IMFSample *s) {
        if (FAILED(hr) || flags & MF_SOURCE_READERF_ENDOFSTREAM) { end = true; SetEvent(ev); return S_OK; }
        if (s) { video++; if (ts <= last) mono = false; last = ts; }
        rd->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, 0, 0, 0, 0);
        return S_OK;
    }
    STDMETHODIMP OnFlush(DWORD) { return S_OK; }
    STDMETHODIMP OnEvent(DWORD, IMFMediaEvent *) { return S_OK; }
};
struct Work : IMFAsyncCallback {
    HANDLE ev = CreateEventA(0, 0, 0, 0);
    STDMETHODIMP QueryInterface(REFIID, void **o) { *o = this; return S_OK; }
    STDMETHODIMP_(ULONG) AddRef() { return 2; } STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetParameters(DWORD *, DWORD *) { return E_NOTIMPL; }
    STDMETHODIMP Invoke(IMFAsyncResult *) { SetEvent(ev); return S_OK; }
};

static const GUID X_CAT_VDEC = { 0xd6c02d4b, 0x6833, 0x45b4, { 0x97, 0x1a, 0x05, 0xa4, 0xb0, 0x4b, 0xab, 0x91 } }, X_CAT_ADEC = { 0x9ea73fb4, 0xef7a, 0x4559, { 0x8d, 0x5d, 0x71, 0x9d, 0x8f, 0x04, 0x26, 0xc7 } };
static const GUID X_RESAMP = { 0xf447b69e, 0x1884, 0x4a7e, { 0x80, 0x55, 0x34, 0x6f, 0x74, 0xd6, 0xed, 0xb3 } }, X_VPROC = { 0x88753b26, 0x5b24, 0x49bd, { 0xb2, 0xe7, 0x0c, 0x44, 0x5c, 0x78, 0xc9, 0x82 } }, X_MP3 = { 0xbbeea841, 0x0a63, 0x4f52, { 0xa7, 0xab, 0xa9, 0xb3, 0xa8, 0x4e, 0xd3, 0x8a } };
static IMFTransform *find(const GUID &cat, const GUID &major, const GUID &sub) {
    MFT_REGISTER_TYPE_INFO in = { major, sub }; IMFActivate **l = 0; UINT32 n = 0; IMFTransform *t = 0;
    CHECK(MFTEnumEx(cat, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in, 0, &l, &n) == S_OK && n == 1);
    if (!n) return 0;
    UINT32 k = 0; CHECK(l[0]->GetStringLength(MFT_FRIENDLY_NAME_Attribute, &k) == S_OK && k > 5);
    CHECK(l[0]->ActivateObject(IID_IMFTransform, (void **)&t) == S_OK && t); l[0]->Release(); CoTaskMemFree(l);
    return t;
}
static bool pick(IMFTransform *t, const GUID &want) { // chọn kiểu ra như game: hỏi lần lượt
    for (DWORD i = 0; ; i++) { IMFMediaType *m = 0; GUID g; if (t->GetOutputAvailableType(0, i, &m) != S_OK) return false; m->GetGUID(MF_MT_SUBTYPE, &g); const bool ok = g == want && t->SetOutputType(0, m, 0) == S_OK; m->Release(); if (ok) return true; }
}
struct Out { int n = 0, change = 0; long long bytes = 0; unsigned long long h = 1469598103934665603ull; LONGLONG last = -(1ll << 60); bool order = true; };
static HRESULT pull(IMFTransform *t, Out &o, const GUID &want) {
    for (;;) {
        MFT_OUTPUT_STREAM_INFO si; t->GetOutputStreamInfo(0, &si); MFT_OUTPUT_DATA_BUFFER d = {}; IMFMediaBuffer *b = 0; DWORD st = 0;
        MFCreateSample(&d.pSample); MFCreateMemoryBuffer(si.cbSize, &b); d.pSample->AddBuffer(b);
        const HRESULT hr = t->ProcessOutput(0, 1, &d, &st);
        if (hr == S_OK) { BYTE *p; DWORD n; b->Lock(&p, 0, &n); o.h = fnv(p, n, o.h); o.n++; o.bytes += n; b->Unlock(); LONGLONG ts = -1; d.pSample->GetSampleTime(&ts); if (ts <= o.last) o.order = false; o.last = ts; }
        b->Release(); d.pSample->Release();
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) { o.change++; if (!pick(t, want)) return E_FAIL; continue; }
        if (hr != S_OK) return hr;
    }
}
static Out run(IMFTransform *t, IMFSourceReader *r, DWORD stream, const GUID &want) {
    Out o; DWORD ix, fl; LONGLONG ts; IMFSample *s;
    while (r->ReadSample(stream, 0, &ix, &fl, &ts, &s) == S_OK && !(fl & MF_SOURCE_READERF_ENDOFSTREAM)) { if (!s) continue; HRESULT hr = t->ProcessInput(0, s, 0); if (hr == MF_E_NOTACCEPTING) { pull(t, o, want); hr = t->ProcessInput(0, s, 0); } CHECK(hr == S_OK); s->Release(); CHECK(pull(t, o, want) == MF_E_TRANSFORM_NEED_MORE_INPUT); }
    CHECK(t->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0) == S_OK); CHECK(pull(t, o, want) == MF_E_TRANSFORM_NEED_MORE_INPUT);
    return o;
}
static void transforms(const WCHAR *url, int nv) {
    IMFSourceReader *r = 0, *q = 0; IMFMediaType *mt = 0, *m2 = 0; DWORD ix, fl; LONGLONG ts; IMFSample *s; IMFMediaBuffer *b; BYTE *p; DWORD n;
    CHECK(MFCreateSourceReaderFromURL(url, 0, &r) == S_OK && MFCreateSourceReaderFromURL(url, 0, &q) == S_OK);
    // hình: mẫu nén qua bộ giải mã rời phải ra đúng như SourceReader tự giải mã
    const DWORD V = MF_SOURCE_READER_FIRST_VIDEO_STREAM, A = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    CHECK(r->GetNativeMediaType(V, 0, &mt) == S_OK && r->SetCurrentMediaType(V, 0, mt) == S_OK);
    IMFTransform *t = find(X_CAT_VDEC, MFMediaType_Video, MFVideoFormat_H264); if (!t) return;
    CHECK(t->GetOutputAvailableType(0, 0, &m2) == MF_E_TRANSFORM_TYPE_NOT_SET); CHECK(t->SetInputType(0, mt, 0) == S_OK); CHECK(pick(t, MFVideoFormat_NV12));
    Out o = run(t, r, V, MFVideoFormat_NV12);
    MFCreateMediaType(&m2); m2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); m2->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); CHECK(q->SetCurrentMediaType(V, 0, m2) == S_OK); m2->Release();
    unsigned long long h = 1469598103934665603ull; while (q->ReadSample(V, 0, &ix, &fl, &ts, &s) == S_OK && s) { s->ConvertToContiguousBuffer(&b); b->Lock(&p, 0, &n); h = fnv(p, n, h); b->Unlock(); b->Release(); s->Release(); }
    printf("MFT H264: %d anh, doi kieu %d lan, khop SourceReader: %d\n", o.n, o.change, o.h == h); CHECK(o.n == nv && o.h == h && o.order && !o.change);
    // không khai cỡ trước: bộ giải mã phải báo đổi kiểu rồi mới ra ảnh
    PROPVARIANT v; PropVariantInit(&v); v.vt = VT_I8; mt->DeleteItem(MF_MT_FRAME_SIZE); CHECK(t->SetInputType(0, mt, 0) == S_OK);
    { IMFMediaType *z = 0; CHECK(MFCreateMediaType(&z) == S_OK); z->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); z->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264); CHECK(t->SetInputType(0, z, MFT_SET_TYPE_TEST_ONLY) == S_OK); MFSetAttributeSize(z, MF_MT_FRAME_SIZE, 1280, 720); UINT8 *bl = 0; UINT32 bn = 0; CHECK(mt->GetAllocatedBlob(MF_MT_MPEG_SEQUENCE_HEADER, &bl, &bn) == S_OK && bn > 8 && bl[3] == 1); z->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER, bl, bn); CoTaskMemFree(bl); CHECK(t->SetInputType(0, z, 0) == S_OK && pick(t, MFVideoFormat_NV12)); z->Release(); }
    IMFSourceReader *r2 = 0; CHECK(MFCreateSourceReaderFromURL(url, 0, &r2) == S_OK && r2->SetCurrentMediaType(V, 0, mt) == S_OK); o = run(t, r2, V, MFVideoFormat_NV12); r2->Release(); printf("MFT H264 khai sai co: %d anh, doi kieu %d lan\n", o.n, o.change); CHECK(o.n > 0 && o.change == 1 && o.h == h);
    t->Release(); mt->Release();
    // tiếng
    CHECK(r->GetNativeMediaType(A, 0, &mt) == S_OK && r->SetCurrentMediaType(A, 0, mt) == S_OK);
    t = find(X_CAT_ADEC, MFMediaType_Audio, MFAudioFormat_AAC); if (!t) return;
    CHECK(t->SetInputType(0, mt, 0) == S_OK && pick(t, MFAudioFormat_PCM)); mt->Release(); o = run(t, r, A, MFAudioFormat_PCM); t->Release();
    MFCreateMediaType(&m2); m2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); m2->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM); CHECK(q->SetCurrentMediaType(A, 0, m2) == S_OK);
    h = 1469598103934665603ull; long long bytes = 0; while (q->ReadSample(A, 0, &ix, &fl, &ts, &s) == S_OK && s) { s->ConvertToContiguousBuffer(&b); b->Lock(&p, 0, &n); h = fnv(p, n, h); bytes += n; b->Unlock(); b->Release(); s->Release(); }
    printf("MFT AAC: %d mau, khop SourceReader: %d\n", o.n, o.h == h); CHECK(o.n > 0 && o.h == h && o.bytes == bytes && o.order);
    // SourceReader đổi tần số, số kênh, cỡ hình
    m2->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100); m2->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1); m2->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); CHECK(q->SetCurrentMediaType(A, 0, m2) == S_OK); q->SetCurrentPosition(GUID(), v);
    long long fr = 0; while (q->ReadSample(A, 0, &ix, &fl, &ts, &s) == S_OK && s) { s->GetTotalLength(&n); fr += n / 2; s->Release(); }
    printf("doi 44100 Hz mot kenh: %lld khung tu %lld\n", fr, bytes / 4); CHECK(llabs(fr - bytes / 4 * 44100 / 48000) < 1200); m2->Release();
    MFCreateMediaType(&m2); m2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); m2->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32); MFSetAttributeSize(m2, MF_MT_FRAME_SIZE, 320, 180); CHECK(q->SetCurrentMediaType(V, 0, m2) == S_OK); q->SetCurrentPosition(GUID(), v);
    CHECK(q->ReadSample(V, 0, &ix, &fl, &ts, &s) == S_OK && s && s->GetTotalLength(&n) == S_OK && n == 320 * 180 * 4); if (s) s->Release(); m2->Release();
    r->Release(); q->Release();
    // bộ đổi tiếng rời: sóng sin 1 kHz từ 48000 về 44100
    CHECK(CoCreateInstance(X_RESAMP, 0, CLSCTX_INPROC_SERVER, IID_IMFTransform, (void **)&t) == S_OK);
    WAVEFORMATEX wf = { WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0 }; MFCreateMediaType(&m2); CHECK(MFInitMediaTypeFromWaveFormatEx(m2, &wf, sizeof wf) == S_OK && t->SetInputType(0, m2, 0) == S_OK); m2->Release();
    WAVEFORMATEX wo = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 }; MFCreateMediaType(&m2); CHECK(MFInitMediaTypeFromWaveFormatEx(m2, &wo, sizeof wo) == S_OK && t->SetOutputType(0, m2, 0) == S_OK); m2->Release();
    long long got = 0; int at = 0; double worst = 0;
    auto take = [&] { for (;;) { MFT_OUTPUT_DATA_BUFFER d = {}; DWORD st; MFCreateSample(&d.pSample); MFCreateMemoryBuffer(40000, &b); d.pSample->AddBuffer(b); const HRESULT hr = t->ProcessOutput(0, 1, &d, &st); if (hr == S_OK) { b->Lock(&p, 0, &n); for (DWORD i = 0; i < n / 4; i++, got++) { const double e = fabs(((short *)p)[i * 2] / 32768.0 - 0.5 * sin(2 * 3.14159265358979 * 1000 * got / 44100)); if (got > 200 && got < 44000 && e > worst) worst = e; } b->Unlock(); } b->Release(); d.pSample->Release(); if (hr != S_OK) { CHECK(hr == MF_E_TRANSFORM_NEED_MORE_INPUT); break; } } };
    for (int k = 0; k < 48; k++) { MFCreateMemoryBuffer(8000, &b); b->Lock(&p, 0, 0); for (int i = 0; i < 1000; i++, at++) ((float *)p)[i * 2] = ((float *)p)[i * 2 + 1] = (float)(0.5 * sin(2 * 3.14159265358979 * 1000 * at / 48000)); b->Unlock(); b->SetCurrentLength(8000); MFCreateSample(&s); s->AddBuffer(b); b->Release(); CHECK(t->ProcessInput(0, s, 0) == S_OK); s->Release(); take(); }
    t->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0); take(); t->Release();
    printf("doi tieng roi: %lld khung, lech lon nhat %.5f\n", got, worst); CHECK(llabs(got - 44100) < 5 && worst < 0.001);
    // bộ đổi hình: NV12 xám ra RGB32 thu nhỏ
    CHECK(CoCreateInstance(X_VPROC, 0, CLSCTX_INPROC_SERVER, IID_IMFTransform, (void **)&t) == S_OK);
    MFCreateMediaType(&m2); m2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); m2->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); MFSetAttributeSize(m2, MF_MT_FRAME_SIZE, 64, 64); CHECK(t->SetInputType(0, m2, 0) == S_OK); m2->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32); MFSetAttributeSize(m2, MF_MT_FRAME_SIZE, 32, 32); CHECK(t->SetOutputType(0, m2, 0) == S_OK); m2->Release();
    MFCreateMemoryBuffer(6144, &b); b->Lock(&p, 0, 0); memset(p, 235, 4096); memset(p + 4096, 128, 2048); b->Unlock(); b->SetCurrentLength(6144); MFCreateSample(&s); s->AddBuffer(b); b->Release(); s->SetSampleTime(5); CHECK(t->ProcessInput(0, s, 0) == S_OK && t->ProcessInput(0, s, 0) == MF_E_NOTACCEPTING); s->Release();
    MFT_OUTPUT_DATA_BUFFER d = {}; DWORD st; MFCreateSample(&d.pSample); MFCreateMemoryBuffer(4096, &b); d.pSample->AddBuffer(b); CHECK(t->ProcessOutput(0, 1, &d, &st) == S_OK); b->Lock(&p, 0, &n); CHECK(n == 4096 && p[0] == 255 && p[1] == 255 && p[4000] == 255); b->Unlock(); b->Release(); CHECK(d.pSample->GetSampleTime(&ts) == S_OK && ts == 5); d.pSample->Release(); t->Release();
    // nguồn qua IMFSourceResolver
    IMFSourceResolver *rv = 0; IUnknown *u = 0; MF_OBJECT_TYPE ot; IMFMediaSource *ms = 0; IMFPresentationDescriptor *pd = 0; IMFStreamDescriptor *sd = 0; IMFMediaTypeHandler *mh = 0; BOOL on; DWORD cnt = 0; GUID g;
    CHECK(MFCreateSourceResolver(&rv) == S_OK && rv->CreateObjectFromURL(url, MF_RESOLUTION_MEDIASOURCE, 0, &ot, &u) == S_OK && ot == MF_OBJECT_MEDIASOURCE && u->QueryInterface(IID_IMFMediaSource, (void **)&ms) == S_OK);
    if (ms) { CHECK(ms->CreatePresentationDescriptor(&pd) == S_OK && pd->GetStreamDescriptorCount(&cnt) == S_OK && cnt == 2 && pd->GetStreamDescriptorByIndex(0, &on, &sd) == S_OK && on && sd->GetMediaTypeHandler(&mh) == S_OK && mh->GetMajorType(&g) == S_OK && (g == MFMediaType_Video || g == MFMediaType_Audio)); mh->Release(); sd->Release(); pd->Release(); CHECK(MFCreateSourceReaderFromMediaSource(ms, 0, &r) == S_OK && r->ReadSample(V, 0, &ix, &fl, &ts, &s) == S_OK && s); if (s) s->Release(); r->Release(); ms->Shutdown(); ms->Release(); u->Release(); }
    rv->Release();
}

static COLORREF pixel(HDC dc, int x, int y) { static COLORREF (WINAPI *f)(HDC, int, int) = (COLORREF (WINAPI *)(HDC, int, int))(void *)GetProcAddress(LoadLibraryA("gdi32.dll"), "GetPixel"); return f(dc, x, y); }
static void directshow(const WCHAR *file) { // như game cũ: dựng đồ thị, đưa cửa sổ, chạy, chờ hết
    IGraphBuilder *g = 0; IMediaControl *mc = 0; IMediaEventEx *me = 0; IMediaSeeking *ms = 0; IVideoWindow *vw = 0; IBasicVideo *bv = 0; IBasicAudio *ba = 0; IBaseFilter *vmr = 0; IVMRWindowlessControl9 *wc = 0; IVMRFilterConfig9 *fc = 0;
    HWND w = CreateWindowA("STATIC", "phim", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, 0, 0, 0, 0); MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
    CHECK(CoCreateInstance(CLSID_FilterGraph, 0, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g) == S_OK); if (!g) return;
    CHECK(g->RenderFile(L"C:\\khong-co.avi", 0) != S_OK && g->RenderFile(file, 0) == S_OK);
    CHECK(g->QueryInterface(IID_IMediaControl, (void **)&mc) == S_OK && g->QueryInterface(IID_IMediaEventEx, (void **)&me) == S_OK && g->QueryInterface(IID_IMediaSeeking, (void **)&ms) == S_OK && g->QueryInterface(IID_IVideoWindow, (void **)&vw) == S_OK && g->QueryInterface(IID_IBasicVideo, (void **)&bv) == S_OK && g->QueryInterface(IID_IBasicAudio, (void **)&ba) == S_OK);
    long W = 0, H = 0; CHECK(bv->GetVideoSize(&W, &H) == S_OK && W == 640 && H == 360); CHECK(vw->put_Owner((OAHWND)w) == S_OK && vw->SetWindowPosition(20, 10, 320, 180) == S_OK && ba->put_Volume(-600) == S_OK);
    LONGLONG d = 0, at = 0; CHECK(ms->GetDuration(&d) == S_OK && d > 35000000 && d < 45000000); at = d - 8000000; CHECK(ms->SetPositions(&at, AM_SEEKING_AbsolutePositioning, 0, AM_SEEKING_NoPositioning) == S_OK && me->SetNotifyWindow((OAHWND)w, WM_APP + 1, 7) == S_OK);
    long code = 0; const DWORD t0 = GetTickCount(); CHECK(mc->Run() == S_OK && me->WaitForCompletion(300, &code) == E_ABORT); OAFilterState st = 0; CHECK(mc->GetState(0, &st) == S_OK && st == State_Running && ms->GetCurrentPosition(&at) == S_OK && at >= d - 8000000);
    CHECK(me->WaitForCompletion(20000, &code) == S_OK && code == EC_COMPLETE); const DWORD ms_ = GetTickCount() - t0; printf("DirectShow: %ldx%ld, doan cuoi 0.8 giay chay het %lu ms\n", W, H, ms_); CHECK(ms_ > 600);
    LONG_PTR a, b; CHECK(me->GetEvent(&code, &a, &b, 0) == S_OK && code == EC_COMPLETE && me->GetEvent(&code, &a, &b, 0) == E_ABORT); bool got = false; while (PeekMessageA(&m, w, WM_APP + 1, WM_APP + 1, PM_REMOVE)) got = m.lParam == 7; CHECK(got);
    HDC dc = GetDC(w); int seen = 0; for (int i = 0; i < 20; i++) if (pixel(dc, 30 + i * 14, 100) != 0) seen++; CHECK(seen > 10 && pixel(dc, 5, 5) == 0); ReleaseDC(w, dc);
    mc->Stop(); mc->Release(); me->Release(); ms->Release(); vw->Release(); bv->Release(); ba->Release(); CHECK(g->Release() == 0);
    CHECK(CoCreateInstance(CLSID_FilterGraph, 0, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g) == S_OK && CoCreateInstance(CLSID_VideoMixingRenderer9, 0, CLSCTX_INPROC_SERVER, IID_IBaseFilter, (void **)&vmr) == S_OK);
    CHECK(vmr->QueryInterface(IID_IVMRFilterConfig9, (void **)&fc) == S_OK && fc->SetRenderingMode(VMR9Mode_Windowless) == S_OK && g->AddFilter(vmr, L"VMR9") == S_OK && vmr->QueryInterface(IID_IVMRWindowlessControl9, (void **)&wc) == S_OK && wc->SetVideoClippingWindow(w) == S_OK);
    RECT rc = { 0, 0, 200, 120 }; CHECK(g->RenderFile(file, 0) == S_OK && wc->GetNativeVideoSize(&W, &H, 0, 0) == S_OK && W == 640 && wc->SetVideoPosition(0, &rc) == S_OK); g->QueryInterface(IID_IMediaControl, (void **)&mc); mc->Run(); Sleep(400);
    dc = GetDC(w); seen = 0; for (int i = 0; i < 20; i++) if (pixel(dc, 5 + i * 9, 60) != 0) seen++; CHECK(seen > 10 && pixel(dc, 300, 200) == 0); ReleaseDC(w, dc);
    mc->Stop(); mc->Release(); wc->Release(); fc->Release(); CHECK(g->Release() == 0 && vmr->Release() == 0); DestroyWindow(w); puts("DirectShow VMR9: xong");
}

// ======== vòng sáu: hàm lẻ, ảnh D3D11, MediaEngine, MediaSession ========
#include <d3d11.h>
#include <mfobjects.h>
#include <evr.h>
template <class T> static T fn(const char *dll, const char *name) { T f = (T)(void *)GetProcAddress(LoadLibraryA(dll), name); if (!f) { printf("thieu ham %s!%s\n", dll, name); bad++; } return f; }
#define FN(dll, name) static auto name##_ = fn<decltype(&name)>(dll, #name)
static const GUID X_DXGIBUF = { 0xe7174cfa, 0x1c9e, 0x48b1, { 0x88, 0x66, 0x62, 0x62, 0x26, 0xbf, 0xc2, 0x58 } }, X_TEX2D = { 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c } };
static const GUID X_VIH = { 0x05589f80, 0xc356, 0x11ce, { 0xbf, 0x01, 0, 0xaa, 0, 0x55, 0x59, 0x5a } }, X_VIH2 = { 0xf72a76a0, 0xeb0a, 0x11d0, { 0xac, 0xe4, 0, 0, 0xc0, 0xcc, 0x16, 0xba } }, X_MF = { 0xaed4ab2d, 0x7326, 0x43cb, { 0x94, 0x64, 0xc8, 0x79, 0xca, 0xb9, 0xc4, 0x3d } };
static LONG beats; static void CALLBACK beat(IUnknown *) { InterlockedIncrement(&beats); }
static void small() {
    typedef HRESULT (WINAPI *Blob)(IMFAttributes *, BYTE *, UINT32); typedef HRESULT (WINAPI *BlobSize)(IMFAttributes *, UINT32 *); typedef HRESULT (WINAPI *FromBlob)(IMFAttributes *, const BYTE *, UINT32);
    IMFAttributes *a = 0, *b = 0; UINT32 n = 0, u = 0; BOOL same = FALSE; MFCreateAttributes(&a, 0); MFCreateAttributes(&b, 0);
    a->SetUINT32(MF_MT_INTERLACE_MODE, 3); a->SetUINT64(MF_MT_FRAME_SIZE, 77ull << 32 | 5); a->SetDouble(MF_MT_FRAME_RATE, 2.5); a->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); a->SetString(MF_MT_MAJOR_TYPE, L"chao em"); a->SetBlob(MF_MT_USER_DATA, (const UINT8 *)"abcde", 5);
    auto size = fn<BlobSize>("mfplat.dll", "MFGetAttributesAsBlobSize"); auto get = fn<Blob>("mfplat.dll", "MFGetAttributesAsBlob"); auto from = fn<FromBlob>("mfplat.dll", "MFInitAttributesFromBlob"); if (!size || !get || !from) return;
    CHECK(size(a, &n) == S_OK && n > 60); BYTE buf[1024]; CHECK(get(a, buf, 10) == MF_E_BUFFERTOOSMALL && get(a, buf, sizeof buf) == S_OK && from(b, buf, n) == S_OK && a->Compare(b, MF_ATTRIBUTES_MATCH_ALL_ITEMS, &same) == S_OK && same); CHECK(from(b, buf, n - 3) == E_INVALIDARG);
    IStream *st = 0; LARGE_INTEGER z = {}; CreateStreamOnHGlobal(0, TRUE, &st); auto ser = fn<HRESULT (WINAPI *)(IMFAttributes *, DWORD, IStream *)>("mfplat.dll", "MFSerializeAttributesToStream"), des = fn<HRESULT (WINAPI *)(IMFAttributes *, DWORD, IStream *)>("mfplat.dll", "MFDeserializeAttributesFromStream");
    CHECK(ser(a, 0, st) == S_OK && st->Seek(z, 0, 0) == S_OK && b->DeleteAllItems() == S_OK && des(b, 0, st) == S_OK && a->Compare(b, MF_ATTRIBUTES_MATCH_ALL_ITEMS, &same) == S_OK && same); st->Release(); a->Release(); b->Release();
    // kiểu hình qua lại giữa ba struct
    IMFMediaType *t = 0, *q = 0; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); MFSetAttributeSize(t, MF_MT_FRAME_SIZE, 640, 360); MFSetAttributeRatio(t, MF_MT_FRAME_RATE, 30, 1); MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 4, 3); t->SetUINT32(MF_MT_INTERLACE_MODE, 2); t->SetUINT32(MF_MT_AVG_BITRATE, 1234567);
    typedef HRESULT (WINAPI *ToAm)(IMFMediaType *, GUID, AM_MEDIA_TYPE **); typedef HRESULT (WINAPI *FromAm)(IMFMediaType *, const AM_MEDIA_TYPE *); auto to = fn<ToAm>("mfplat.dll", "MFCreateAMMediaTypeFromMFMediaType"); auto fa = fn<FromAm>("mfplat.dll", "MFInitMediaTypeFromAMMediaType"); if (!to || !fa) return;
    const GUID *f[3] = { &X_VIH, &X_VIH2, &X_MF };
    for (int i = 0; i < 3; i++) { AM_MEDIA_TYPE *am = 0; CHECK(to(t, *f[i], &am) == S_OK && am && am->formattype == *f[i] && am->cbFormat >= 88); if (!am) continue; if (!i) { VIDEOINFOHEADER *h = (VIDEOINFOHEADER *)am->pbFormat; CHECK(h->bmiHeader.biWidth == 640 && h->bmiHeader.biHeight == 360 && h->bmiHeader.biCompression == MAKEFOURCC('N','V','1','2') && h->AvgTimePerFrame == 333333 && h->dwBitRate == 1234567); }
        MFCreateMediaType(&q); UINT32 w = 0, h = 0, k = 0, d = 0; CHECK(fa(q, am) == S_OK && MFGetAttributeSize(q, MF_MT_FRAME_SIZE, &w, &h) == S_OK && w == 640 && h == 360 && MFGetAttributeRatio(q, MF_MT_FRAME_RATE, &k, &d) == S_OK && k == 30 && d == 1); GUID s; CHECK(q->GetGUID(MF_MT_SUBTYPE, &s) == S_OK && s == MFVideoFormat_NV12); if (i) CHECK(MFGetAttributeRatio(q, MF_MT_PIXEL_ASPECT_RATIO, &k, &d) == S_OK && k == 4 && d == 3); q->Release(); CoTaskMemFree(am->pbFormat); CoTaskMemFree(am); }
    typedef HRESULT (WINAPI *Wrap)(IMFMediaType *, REFGUID, REFGUID, IMFMediaType **); typedef HRESULT (WINAPI *Unwrap)(IMFMediaType *, IMFMediaType **); IMFMediaType *w = 0; q = 0; DWORD eq = 0; CHECK(fn<Wrap>("mfplat.dll", "MFWrapMediaType")(t, MFMediaType_Binary, MFVideoFormat_H264, &w) == S_OK && fn<Unwrap>("mfplat.dll", "MFUnwrapMediaType")(w, &q) == S_OK && q->IsEqual(t, &eq) == S_OK); if (w) w->Release(); if (q) q->Release();
    auto cmp = fn<BOOL (WINAPI *)(IMFMediaType *, IMFMediaType *)>("mfplat.dll", "MFCompareFullToPartialMediaType"); MFCreateMediaType(&q); q->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); CHECK(cmp(t, q)); q->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264); CHECK(!cmp(t, q)); q->Release();
    // bộ cấp mẫu: hết chỗ thì báo, thả ra thì dùng lại
    IMFVideoSampleAllocator *al = 0; auto mk = fn<HRESULT (WINAPI *)(REFIID, void **)>("mfplat.dll", "MFCreateVideoSampleAllocatorEx"); const GUID ia = { 0x86cbc910, 0xe533, 0x4751, { 0x8e, 0x3b, 0xf1, 0x9b, 0x5b, 0x80, 0x6a, 0x03 } }; IMFSample *s[3] = {}; CHECK(mk(ia, (void **)&al) == S_OK && al->AllocateSample(&s[0]) == MF_E_NOT_INITIALIZED && al->InitializeSampleAllocator(2, t) == S_OK);
    CHECK(al->AllocateSample(&s[0]) == S_OK && al->AllocateSample(&s[1]) == S_OK && s[0] != s[1] && al->AllocateSample(&s[2]) == MF_E_SAMPLEALLOCATOR_EMPTY); IMFSample *old = s[0]; DWORD len = 0; CHECK(s[0]->GetTotalLength(&len) == S_OK && len == 640 * 360 * 3 / 2); s[0]->Release(); CHECK(al->AllocateSample(&s[2]) == S_OK && s[2] == old); s[1]->Release(); s[2]->Release(); al->Release(); t->Release();
    // hẹn giờ, nhịp
    Work wk; typedef HRESULT (WINAPI *Sched)(IMFAsyncCallback *, IUnknown *, INT64, ULONGLONG *); auto sched = fn<Sched>("mfplat.dll", "MFScheduleWorkItem"); auto cancel = fn<HRESULT (WINAPI *)(ULONGLONG)>("mfplat.dll", "MFCancelWorkItem"); ULONGLONG key = 0; DWORD t0 = GetTickCount(); CHECK(sched(&wk, 0, -80, &key) == S_OK && WaitForSingleObject(wk.ev, 5000) == WAIT_OBJECT_0 && GetTickCount() - t0 >= 70); CHECK(sched(&wk, 0, -300, &key) == S_OK && cancel(key) == S_OK && cancel(key) == MF_E_NOT_FOUND && WaitForSingleObject(wk.ev, 400) == WAIT_TIMEOUT);
    HANDLE ev = CreateEventA(0, 0, 0, 0); IMFAsyncResult *r = 0; MFCreateAsyncResult(0, &wk, 0, &r); auto wait = fn<HRESULT (WINAPI *)(HANDLE, LONG, IMFAsyncResult *, ULONGLONG *)>("mfplat.dll", "MFPutWaitingWorkItem"); CHECK(wait(ev, 0, r, &key) == S_OK && WaitForSingleObject(wk.ev, 60) == WAIT_TIMEOUT); SetEvent(ev); CHECK(WaitForSingleObject(wk.ev, 2000) == WAIT_OBJECT_0); r->Release();
    DWORD bk = 0; CHECK(fn<HRESULT (WINAPI *)(void (CALLBACK *)(IUnknown *), IUnknown *, DWORD *)>("mfplat.dll", "MFAddPeriodicCallback")(beat, 0, &bk) == S_OK); Sleep(200); CHECK(fn<HRESULT (WINAPI *)(DWORD)>("mfplat.dll", "MFRemovePeriodicCallback")(bk) == S_OK); const LONG b0 = beats; Sleep(60); CHECK(b0 >= 3 && beats == b0);
    // tệp tạm ghi được, đồng hồ trình chiếu, số học
    IMFByteStream *y = 0; ULONG k = 0; char tx[8] = ""; CHECK(fn<HRESULT (WINAPI *)(int, int, int, IMFByteStream **)>("mfplat.dll", "MFCreateTempFile")(3, 2, 0, &y) == S_OK && y->Write((const BYTE *)"xin chao", 8, &k) == S_OK && k == 8 && y->SetCurrentPosition(4) == S_OK && y->Read((BYTE *)tx, 4, &k) == S_OK && k == 4 && !memcmp(tx, "chao", 4)); QWORD ql = 0; CHECK(y->GetLength(&ql) == S_OK && ql == 8); y->Release();
    IMFPresentationClock *pc = 0; IMFPresentationTimeSource *ts = 0; MFTIME now = 0; CHECK(fn<HRESULT (WINAPI *)(IMFPresentationClock **)>("mf.dll", "MFCreatePresentationClock")(&pc) == S_OK && pc->GetTime(&now) == MF_E_CLOCK_NO_TIME_SOURCE && fn<HRESULT (WINAPI *)(IMFPresentationTimeSource **)>("mfplat.dll", "MFCreateSystemTimeSource")(&ts) == S_OK && pc->SetTimeSource(ts) == S_OK && pc->Start(50000000) == S_OK);
    Sleep(100); CHECK(pc->GetTime(&now) == S_OK && now > 50800000 && now < 58000000 && pc->Pause() == S_OK && pc->GetTime(&now) == S_OK); MFTIME n2 = 0; Sleep(30); CHECK(pc->GetTime(&n2) == S_OK && n2 == now); pc->Release(); ts->Release();
    auto md = fn<LONGLONG (WINAPI *)(LONGLONG, LONGLONG, LONGLONG, LONGLONG)>("mfplat.dll", "MFllMulDiv"); CHECK(md(1ll << 40, 1ll << 40, 1ll << 41, 0) == 1ll << 39 && md(1, 1, 0, 0) == _I64_MAX); auto m9 = fn<DWORD (WINAPI *)(DWORD)>("mfplat.dll", "MFMapDX9FormatToDXGIFormat"); CHECK(m9(21) == 87 && m9(MAKEFOURCC('N','V','1','2')) == 103 && m9(12345) == 0);
    auto db = fn<LONG (WINAPI *)(LONG)>("quartz.dll", "AmpFactorToDB"), am = fn<LONG (WINAPI *)(LONG)>("quartz.dll", "DBToAmpFactor"); CHECK(db(65536) == 0 && db(0) == -10000 && am(0) == 65536 && abs(am(-602) - 32768) < 40);
    (void)u; puts("ham le: xong");
}
static BSTR bstr(const WCHAR *s) { static auto f = fn<BSTR (WINAPI *)(const OLECHAR *)>("oleaut32.dll", "SysAllocString"); return f(s); }
static void unbstr(BSTR s) { static auto f = fn<void (WINAPI *)(BSTR)>("oleaut32.dll", "SysFreeString"); f(s); }
struct Gfx { ID3D11Device *dev = 0; ID3D11DeviceContext *ctx = 0; };
static bool read_tex(Gfx &g, ID3D11Texture2D *t, DWORD *out, UINT w, UINT h) { D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0; ID3D11Texture2D *s = 0; if (g.dev->CreateTexture2D(&d, 0, &s)) return false; g.ctx->CopyResource(s, t); D3D11_MAPPED_SUBRESOURCE m; const bool ok = g.ctx->Map(s, 0, D3D11_MAP_READ, 0, &m) == S_OK; if (ok) { for (UINT y = 0; y < h; y++) memcpy(out + y * w, (BYTE *)m.pData + y * m.RowPitch, w * 4); g.ctx->Unmap(s, 0); } s->Release(); return ok; }
static ID3D11Texture2D *make_tex(Gfx &g, UINT w, UINT h, DXGI_FORMAT f, UINT bind) { D3D11_TEXTURE2D_DESC d = {}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = 1; d.BindFlags = bind; ID3D11Texture2D *t = 0; CHECK(g.dev->CreateTexture2D(&d, 0, &t) == S_OK); return t; }
#ifndef __IMFMediaEngineNotify_INTERFACE_DEFINED__ // mingw chưa có mfmediaengine.h: khai đúng phần dùng, theo thứ tự hàm của tài liệu
MIDL_INTERFACE("fee7c112-e776-42b5-9bbf-0048524e2bd5") XNotify : public IUnknown { virtual HRESULT STDMETHODCALLTYPE EventNotify(DWORD ev, DWORD_PTR p1, DWORD p2) = 0; };
struct XEngine : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetError(void **) = 0; virtual HRESULT STDMETHODCALLTYPE SetErrorCode(int) = 0; virtual HRESULT STDMETHODCALLTYPE SetSourceElements(void *) = 0; virtual HRESULT STDMETHODCALLTYPE SetSource(BSTR) = 0; virtual HRESULT STDMETHODCALLTYPE GetCurrentSource(BSTR *) = 0; virtual USHORT STDMETHODCALLTYPE GetNetworkState() = 0; virtual int STDMETHODCALLTYPE GetPreload() = 0; virtual HRESULT STDMETHODCALLTYPE SetPreload(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetBuffered(void **) = 0; virtual HRESULT STDMETHODCALLTYPE Load() = 0; virtual HRESULT STDMETHODCALLTYPE CanPlayType(BSTR, int *) = 0; virtual USHORT STDMETHODCALLTYPE GetReadyState() = 0; virtual BOOL STDMETHODCALLTYPE IsSeeking() = 0; virtual double STDMETHODCALLTYPE GetCurrentTime() = 0; virtual HRESULT STDMETHODCALLTYPE SetCurrentTime(double) = 0; virtual double STDMETHODCALLTYPE GetStartTime() = 0; virtual double STDMETHODCALLTYPE GetDuration() = 0;
    virtual BOOL STDMETHODCALLTYPE IsPaused() = 0; virtual double STDMETHODCALLTYPE GetDefaultPlaybackRate() = 0; virtual HRESULT STDMETHODCALLTYPE SetDefaultPlaybackRate(double) = 0; virtual double STDMETHODCALLTYPE GetPlaybackRate() = 0; virtual HRESULT STDMETHODCALLTYPE SetPlaybackRate(double) = 0; virtual HRESULT STDMETHODCALLTYPE GetPlayed(void **) = 0; virtual HRESULT STDMETHODCALLTYPE GetSeekable(void **) = 0; virtual BOOL STDMETHODCALLTYPE IsEnded() = 0;
    virtual BOOL STDMETHODCALLTYPE GetAutoPlay() = 0; virtual HRESULT STDMETHODCALLTYPE SetAutoPlay(BOOL) = 0; virtual BOOL STDMETHODCALLTYPE GetLoop() = 0; virtual HRESULT STDMETHODCALLTYPE SetLoop(BOOL) = 0; virtual HRESULT STDMETHODCALLTYPE Play() = 0; virtual HRESULT STDMETHODCALLTYPE Pause() = 0; virtual BOOL STDMETHODCALLTYPE GetMuted() = 0; virtual HRESULT STDMETHODCALLTYPE SetMuted(BOOL) = 0; virtual double STDMETHODCALLTYPE GetVolume() = 0; virtual HRESULT STDMETHODCALLTYPE SetVolume(double) = 0;
    virtual BOOL STDMETHODCALLTYPE HasVideo() = 0; virtual BOOL STDMETHODCALLTYPE HasAudio() = 0; virtual HRESULT STDMETHODCALLTYPE GetNativeVideoSize(DWORD *, DWORD *) = 0; virtual HRESULT STDMETHODCALLTYPE GetVideoAspectRatio(DWORD *, DWORD *) = 0; virtual HRESULT STDMETHODCALLTYPE Shutdown() = 0; virtual HRESULT STDMETHODCALLTYPE TransferVideoFrame(IUnknown *, const MFVideoNormalizedRect *, const RECT *, const DWORD *) = 0; virtual HRESULT STDMETHODCALLTYPE OnVideoStreamTick(LONGLONG *) = 0;
};
MIDL_INTERFACE("4d645ace-26aa-4688-9be1-df3516990b93") XFactory : public IUnknown { virtual HRESULT STDMETHODCALLTYPE CreateInstance(DWORD, IMFAttributes *, XEngine **) = 0; };
#endif
struct Note : public XNotify {
    HANDLE ev[32]; LONG cnt[32] = {}; LONG first = 0; Note() { for (auto &h : ev) h = CreateEventA(0, 0, 0, 0); }
    STDMETHODIMP QueryInterface(REFIID, void **o) { *o = this; return S_OK; } STDMETHODIMP_(ULONG) AddRef() { return 2; } STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP EventNotify(DWORD e, DWORD_PTR, DWORD) { if (e < 32) { InterlockedIncrement(&cnt[e]); SetEvent(ev[e]); } if (e == 1009) InterlockedIncrement(&first); return S_OK; }
};
static void settle(IUnknown *u) { for (int i = 0; i < 100; i++) { u->AddRef(); if (u->Release() == 1) return; Sleep(20); } } // việc đang chạy dở trên luồng khác còn giữ một lượt
static bool until(HANDLE h, DWORD ms = 15000) { return WaitForSingleObject(h, ms) == WAIT_OBJECT_0; }
static void d3d(const WCHAR *url) {
    Gfx g; D3D_FEATURE_LEVEL fl; const HRESULT hr = fn<PFN_D3D11_CREATE_DEVICE>("d3d11.dll", "D3D11CreateDevice")(0, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, 0, 0, D3D11_SDK_VERSION, &g.dev, &fl, &g.ctx);
    if (hr != S_OK) { printf("khong co thiet bi D3D11 (%08lx): bo qua phan anh\n", hr); return; }
    static DWORD px[640 * 360], ref[640 * 360];
    // đệm bọc ảnh: ghi qua Lock, đọc lại bằng D3D11, rồi ngược lại
    ID3D11Texture2D *t = make_tex(g, 640, 360, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET); IMFMediaBuffer *b = 0; IMF2DBuffer *b2 = 0; IMFDXGIBuffer *db = 0; BYTE *p; LONG pitch; DWORD mx = 0;
    CHECK(fn<HRESULT (WINAPI *)(REFIID, IUnknown *, UINT, BOOL, IMFMediaBuffer **)>("mfplat.dll", "MFCreateDXGISurfaceBuffer")(X_TEX2D, t, 0, FALSE, &b) == S_OK); if (!b) return;
    CHECK(b->GetMaxLength(&mx) == S_OK && mx == 640 * 360 * 4 && b->QueryInterface(__uuidof(IMF2DBuffer), (void **)&b2) == S_OK && b2->Lock2D(&p, &pitch) == S_OK && pitch == 2560); for (int i = 0; i < 640 * 360; i++) ((DWORD *)p)[i] = i * 2654435761u; CHECK(b2->Unlock2D() == S_OK && b2->Unlock2D() != S_OK && read_tex(g, t, px, 640, 360)); int d = 0; for (int i = 0; i < 640 * 360; i++) d += px[i] != (DWORD)i * 2654435761u; CHECK(d == 0);
    const FLOAT red[4] = { 1, 0, 0, 1 }; ID3D11RenderTargetView *rt = 0; CHECK(g.dev->CreateRenderTargetView(t, 0, &rt) == S_OK); g.ctx->ClearRenderTargetView(rt, red); CHECK(b->Lock(&p, 0, 0) == S_OK && ((DWORD *)p)[12345] == 0xffff0000u && b->Unlock() == S_OK); ID3D11Texture2D *t2 = 0; CHECK(b->QueryInterface(X_DXGIBUF, (void **)&db) == S_OK && db->GetResource(X_TEX2D, (void **)&t2) == S_OK && t2 == t); if (t2) t2->Release(); if (db) db->Release(); b2->Release(); b->Release(); printf("dem boc anh D3D11: %d diem lech\n", d);
    // SourceReader có thiết bị: ảnh trong texture phải bằng ảnh trong đệm
    UINT tok = 0; IMFDXGIDeviceManager *mg = 0; CHECK(fn<HRESULT (WINAPI *)(UINT *, IMFDXGIDeviceManager **)>("mfplat.dll", "MFCreateDXGIDeviceManager")(&tok, &mg) == S_OK && mg->ResetDevice(g.dev, tok) == S_OK);
    const GUID RD3D = { 0xec822da2, 0xe1e9, 0x4b29, { 0xa0, 0xd8, 0x56, 0x3c, 0x71, 0x9f, 0x52, 0x69 } }; IMFAttributes *at = 0; MFCreateAttributes(&at, 1); at->SetUnknown(RD3D, mg); IMFSourceReader *r = 0; IMFMediaType *mt = 0; IMFSample *s = 0; DWORD ix, fg; LONGLONG ts; const DWORD V = MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    CHECK(MFCreateSourceReaderFromURL(url, at, &r) == S_OK); MFCreateMediaType(&mt); mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32); CHECK(r->SetCurrentMediaType(V, 0, mt) == S_OK);
    LONGLONG refts[8] = {}; static DWORD frames[8][640 * 360]; for (int i = 0; i < 8; i++) { CHECK(r->ReadSample(V, 0, &ix, &fg, &ts, &s) == S_OK && s); if (!s) break; s->GetBufferByIndex(0, &b); t2 = 0; db = 0; CHECK(b->QueryInterface(X_DXGIBUF, (void **)&db) == S_OK && db->GetResource(X_TEX2D, (void **)&t2) == S_OK); b->Lock(&p, 0, 0); memcpy(frames[i], p, 640 * 360 * 4); refts[i] = ts; if (t2) { CHECK(read_tex(g, t2, px, 640, 360)); d = 0; for (int k = 0; k < 640 * 360; k++) d += (px[k] ^ ((DWORD *)p)[k]) & 0xffffff ? 1 : 0; CHECK(d == 0); t2->Release(); } if (db) db->Release(); b->Unlock(); b->Release(); s->Release(); }
    puts("SourceReader ra texture D3D11: xong");
    UINT sup = 0; const bool nv = g.dev->CheckFormatSupport(DXGI_FORMAT_NV12, &sup) == S_OK && sup & D3D11_FORMAT_SUPPORT_TEXTURE2D;
    if (nv) { PROPVARIANT v; PropVariantInit(&v); v.vt = VT_I8; r->SetCurrentPosition(GUID(), v); mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); CHECK(r->SetCurrentMediaType(V, 0, mt) == S_OK && r->ReadSample(V, 0, &ix, &fg, &ts, &s) == S_OK && s); if (s) { s->GetBufferByIndex(0, &b); db = 0; t2 = 0; CHECK(b->QueryInterface(X_DXGIBUF, (void **)&db) == S_OK && db->GetResource(X_TEX2D, (void **)&t2) == S_OK); if (t2) { D3D11_TEXTURE2D_DESC td; t2->GetDesc(&td); CHECK(td.Format == DXGI_FORMAT_NV12 && td.Width == 640 && td.Height == 360); t2->Release(); } db->Release(); b->Release(); s->Release(); } }
    if (nv) { // bộ giải mã rời nhận thiết bị: tự cấp mẫu, ảnh NV12 trong texture bằng ảnh trong đệm
        IMFSourceReader *q = 0; IMFMediaType *nt = 0; IMFTransform *h = find(X_CAT_VDEC, MFMediaType_Video, MFVideoFormat_H264); UINT32 aware = 0; IMFAttributes *ha = 0; MFCreateSourceReaderFromURL(url, 0, &q); CHECK(h && h->GetAttributes(&ha) == S_OK && ha->GetUINT32(GUID{ 0x206b4fc8, 0xfcf9, 0x4c51, { 0xaf, 0xe3, 0x97, 0x64, 0x36, 0x9e, 0x33, 0xa0 } }, &aware) == S_OK && aware); if (ha) ha->Release();
        CHECK(h->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)mg) == S_OK && q->GetNativeMediaType(V, 0, &nt) == S_OK && q->SetCurrentMediaType(V, 0, nt) == S_OK && h->SetInputType(0, nt, 0) == S_OK && pick(h, MFVideoFormat_NV12)); MFT_OUTPUT_STREAM_INFO si; CHECK(h->GetOutputStreamInfo(0, &si) == S_OK && si.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES); int got_ = 0, off = 0;
        for (int i = 0; i < 20 && got_ < 3; i++) { if (q->ReadSample(V, 0, &ix, &fg, &ts, &s) != S_OK || !s) break; h->ProcessInput(0, s, 0); s->Release(); MFT_OUTPUT_DATA_BUFFER o = {}; DWORD st = 0; if (h->ProcessOutput(0, 1, &o, &st) != S_OK || !o.pSample) continue; got_++; o.pSample->GetBufferByIndex(0, &b); db = 0; t2 = 0; CHECK(b->QueryInterface(X_DXGIBUF, (void **)&db) == S_OK && db->GetResource(X_TEX2D, (void **)&t2) == S_OK); IMFMediaBuffer *wb = 0; BYTE *p2 = 0;
            if (t2) { CHECK(fn<HRESULT (WINAPI *)(REFIID, IUnknown *, UINT, BOOL, IMFMediaBuffer **)>("mfplat.dll", "MFCreateDXGISurfaceBuffer")(X_TEX2D, t2, 0, FALSE, &wb) == S_OK); DWORD n1 = 0; if (wb && wb->Lock(&p2, &n1, 0) == S_OK) { b->Lock(&p, 0, 0); CHECK(n1 == 640 * 360 * 3 / 2); off += memcmp(p, p2, 640 * 360 * 3 / 2) != 0; b->Unlock(); wb->Unlock(); } else off++; if (wb) wb->Release(); t2->Release(); } if (db) db->Release(); b->Release(); o.pSample->Release(); }
        printf("MFT H264 ra texture NV12: %d anh, %d anh lech\n", got_, off); CHECK(got_ == 3 && off == 0); h->Release(); nt->Release(); q->Release();
    }
    printf("texture NV12: %s\n", nv ? "co" : "lop D3D11 chua nhan");
    r->Release(); mt->Release(); at->Release();
    // MediaEngine
    CoInitializeEx(0, COINIT_MULTITHREADED); const CLSID CF = { 0xb44392da, 0x499b, 0x446b, { 0xa4, 0xcb, 0x00, 0x5f, 0xea, 0xd0, 0xe6, 0xd5 } }; const GUID IF = { 0x4d645ace, 0x26aa, 0x4688, { 0x9b, 0xe1, 0xdf, 0x35, 0x16, 0x99, 0x0b, 0x93 } }, CB = { 0xc60381b8, 0x83a4, 0x41f8, { 0xa3, 0xd0, 0xde, 0x05, 0x07, 0x68, 0x49, 0xa9 } }, DM = { 0x065702da, 0x1094, 0x486d, { 0x86, 0x17, 0xee, 0x7c, 0xc4, 0xee, 0x46, 0x48 } };
    XFactory *cf = 0; XEngine *e = 0; Note note; CHECK(CoCreateInstance(CF, 0, CLSCTX_INPROC_SERVER, IF, (void **)&cf) == S_OK); if (!cf) return; MFCreateAttributes(&at, 3); CHECK(cf->CreateInstance(0, at, &e) != S_OK); at->SetUnknown(CB, &note); at->SetUnknown(DM, mg); at->SetUINT32(GUID{ 0x5066893c, 0x8cf9, 0x42bc, { 0x8b, 0x8a, 0x47, 0x22, 0x12, 0xe5, 0x27, 0x26 } }, DXGI_FORMAT_B8G8R8A8_UNORM); CHECK(cf->CreateInstance(0, at, &e) == S_OK); if (!e) return;
    BSTR bad_ = bstr(L"C:\\khong-co.mp4"), u = bstr(url), got = 0; CHECK(e->SetSource(bad_) == S_OK && until(note.ev[5])); CHECK(e->SetSource(u) == S_OK && until(note.ev[14]) && e->GetCurrentSource(&got) == S_OK && !wcscmp(got, url)); unbstr(bad_); unbstr(u); unbstr(got);
    DWORD W = 0, H = 0; CHECK(e->GetNativeVideoSize(&W, &H) == S_OK && W == 640 && H == 360 && e->HasVideo() && e->HasAudio() && e->IsPaused() && e->GetDuration() > 3.5 && e->GetDuration() < 4.5 && e->GetReadyState() == 4);
    LONGLONG pts = -1; int spin = 0; while (e->OnVideoStreamTick(&pts) != S_OK && spin++ < 1000) Sleep(5); CHECK(pts == refts[0] && e->OnVideoStreamTick(&pts) == S_FALSE); // đang dừng: chỉ có khung đầu
    const RECT full = { 0, 0, 640, 360 }; const DWORD black = 0xff000000u; CHECK(e->TransferVideoFrame(t, 0, &full, &black) == S_OK && read_tex(g, t, px, 640, 360)); d = 0; for (int k = 0; k < 640 * 360; k++) d += (px[k] ^ frames[0][k]) & 0xffffff ? 1 : 0; printf("MediaEngine khung dau: %d diem lech\n", d); CHECK(d == 0);
    ID3D11Texture2D *half = make_tex(g, 400, 300, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET); const RECT in = { 40, 38, 360, 218 }; const DWORD green = 0xff00ff00u; CHECK(e->TransferVideoFrame(half, 0, &in, &green) == S_OK && read_tex(g, half, ref, 400, 300) && ref[0] == 0xff00ff00u && ref[399 + 299 * 400] == 0xff00ff00u); long long diff = 0; for (int y = 0; y < 180; y++) for (int x = 0; x < 320; x++) { const DWORD c = ref[(y + 38) * 400 + x + 40]; int avg = 0; for (int k = 0; k < 4; k++) avg += frames[0][(y * 2 + k / 2) * 640 + x * 2 + k % 2] >> 8 & 255; diff += abs((int)(c >> 8 & 255) - avg / 4); } printf("thu nho ve anh RGBA: lech trung binh %.2f\n", diff / 57600.); CHECK(diff / 57600. < 2);
    CHECK(e->SetVolume(0.25) == S_OK && e->GetVolume() == 0.25 && e->SetVolume(2) == E_INVALIDARG && e->SetMuted(TRUE) == S_OK && e->GetMuted() && e->SetMuted(FALSE) == S_OK); e->SetVolume(0.1);
    CHECK(e->Play() == S_OK && until(note.ev[13]) && !e->IsPaused()); int fr = 0; LONGLONG last = -1; bool up = true; const DWORD t0 = GetTickCount(); while (GetTickCount() - t0 < 1000 || (fr < 5 && GetTickCount() - t0 < 2500)) { if (e->OnVideoStreamTick(&pts) == S_OK) { fr++; if (pts <= last) up = false; last = pts; } Sleep(3); } const double at1 = e->GetCurrentTime(), el = (GetTickCount() - t0) / 1000.; printf("MediaEngine 1 giay: %d khung, dong ho %.2f\n", fr, at1); CHECK(fr >= 5 && up && at1 > 0.3 && at1 < el + 0.6);
    CHECK(e->Pause() == S_OK && until(note.ev[9])); const double p1 = e->GetCurrentTime(); Sleep(100); CHECK(fabs(e->GetCurrentTime() - p1) < 0.03); CHECK(e->SetCurrentTime(e->GetDuration() - 0.5) == S_OK && until(note.ev[17]) && fabs(e->GetCurrentTime() - (e->GetDuration() - 0.5)) < 0.05 && !e->IsSeeking());
    ResetEvent(note.ev[19]); CHECK(e->Play() == S_OK && until(note.ev[19]) && e->IsEnded()); ResetEvent(note.ev[17]); CHECK(e->SetLoop(TRUE) == S_OK && e->SetCurrentTime(e->GetDuration() - 0.3) == S_OK && until(note.ev[17]) && e->Play() == S_OK && until(note.ev[17]) && !e->IsEnded()); Sleep(150); CHECK(e->GetCurrentTime() < 2);
    CHECK(e->Shutdown() == S_OK && e->Play() == MF_E_SHUTDOWN); settle(e); CHECK(e->Release() == 0); cf->Release(); at->Release(); half->Release(); rt->Release(); t->Release(); mg->Release(); puts("MediaEngine: xong");
}
static HRESULT next_event(IMFMediaSession *s, MediaEventType want, IMFMediaEvent **out = 0) { for (int i = 0; i < 40; i++) { IMFMediaEvent *e = 0; MediaEventType t; HRESULT st = S_OK; if (s->GetEvent(0, &e) != S_OK) return E_FAIL; e->GetType(&t); e->GetStatus(&st); if (t == want) { if (out) *out = e; else e->Release(); return st; } e->Release(); } return E_FAIL; }
static void session(const WCHAR *url) { static const GUID zero = {};
    IMFMediaSession *ss = 0; IMFTopology *tp = 0, *back = 0; IMFSourceResolver *rv = 0; IMFMediaSource *ms = 0; IUnknown *u = 0; IMFPresentationDescriptor *pd = 0; MF_OBJECT_TYPE ot; DWORD n = 0; HWND w = CreateWindowA("STATIC", "phien", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 340, 240, 0, 0, 0, 0); MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
    CHECK(fn<HRESULT (WINAPI *)(IMFAttributes *, IMFMediaSession **)>("mf.dll", "MFCreateMediaSession")(0, &ss) == S_OK && fn<HRESULT (WINAPI *)(IMFTopology **)>("mf.dll", "MFCreateTopology")(&tp) == S_OK); auto node = fn<HRESULT (WINAPI *)(MF_TOPOLOGY_TYPE, IMFTopologyNode **)>("mf.dll", "MFCreateTopologyNode");
    CHECK(MFCreateSourceResolver(&rv) == S_OK && rv->CreateObjectFromURL(url, MF_RESOLUTION_MEDIASOURCE, 0, &ot, &u) == S_OK && u->QueryInterface(IID_IMFMediaSource, (void **)&ms) == S_OK && ms->CreatePresentationDescriptor(&pd) == S_OK && pd->GetStreamDescriptorCount(&n) == S_OK); if (!ms || !pd) return;
    const GUID NS = { 0x835c58ec, 0xe075, 0x4bc7, { 0xbc, 0xba, 0x4d, 0xe0, 0x00, 0xdf, 0x9a, 0xe6 } }, NP = { 0x835c58ed, 0xe075, 0x4bc7, { 0xbc, 0xba, 0x4d, 0xe0, 0x00, 0xdf, 0x9a, 0xe6 } }, NSD = { 0x835c58ee, 0xe075, 0x4bc7, { 0xbc, 0xba, 0x4d, 0xe0, 0x00, 0xdf, 0x9a, 0xe6 } };
    for (DWORD i = 0; i < n; i++) { BOOL on; IMFStreamDescriptor *sd = 0; IMFMediaTypeHandler *h = 0; GUID mj; pd->GetStreamDescriptorByIndex(i, &on, &sd); sd->GetMediaTypeHandler(&h); h->GetMajorType(&mj); IMFTopologyNode *a = 0, *b = 0, *z = 0; IMFActivate *ac = 0; DWORD k = 9; CHECK(node(MF_TOPOLOGY_SOURCESTREAM_NODE, &a) == S_OK && node(MF_TOPOLOGY_OUTPUT_NODE, &b) == S_OK); a->SetUnknown(NS, ms); a->SetUnknown(NP, pd); a->SetUnknown(NSD, sd);
        CHECK((mj == MFMediaType_Audio ? fn<HRESULT (WINAPI *)(IMFActivate **)>("mf.dll", "MFCreateAudioRendererActivate")(&ac) : fn<HRESULT (WINAPI *)(HWND, IMFActivate **)>("mf.dll", "MFCreateVideoRendererActivate")(w, &ac)) == S_OK); CHECK(b->SetObject(ac) == S_OK && tp->AddNode(a) == S_OK && tp->AddNode(b) == S_OK && tp->AddNode(a) == E_INVALIDARG && a->ConnectOutput(0, b, 0) == S_OK && b->GetInput(0, &z, &k) == S_OK && z == a && k == 0); if (z) z->Release(); a->Release(); b->Release(); ac->Release(); h->Release(); sd->Release(); }
    WORD cn = 0; CHECK(tp->GetNodeCount(&cn) == S_OK && cn == n * 2); MF_TOPOSTATUS ts = (MF_TOPOSTATUS)0; IMFMediaEvent *ev = 0; CHECK(ss->SetTopology(0, tp) == S_OK && next_event(ss, MESessionTopologySet) == S_OK && next_event(ss, MESessionTopologyStatus, &ev) == S_OK); if (ev) { UINT32 v = 0; CHECK(ev->GetUINT32(GUID{ 0x30c5018d, 0x9a53, 0x454b, { 0xad, 0x9e, 0x6d, 0x5f, 0x8f, 0xa7, 0xc4, 0x3b } }, &v) == S_OK && v == 100); ev->Release(); } (void)ts;
    TOPOID id = 0; tp->GetTopologyID(&id); CHECK(ss->GetFullTopology(1, 0, &back) == S_OK); if (back) back->Release();
    PROPVARIANT v; PropVariantInit(&v); v.vt = VT_I8; v.hVal.QuadPart = 10000000; CHECK(ss->Start(&zero, &v) == S_OK && next_event(ss, MESessionStarted) == S_OK);
    auto svc = fn<HRESULT (WINAPI *)(IUnknown *, REFGUID, REFIID, void **)>("mf.dll", "MFGetService"); IMFVideoDisplayControl *dc = 0; const GUID VR = { 0x1092a86c, 0xab1a, 0x459a, { 0xa3, 0x36, 0x83, 0x1f, 0xbc, 0x4d, 0x11, 0xff } }, ID = { 0xa490b1e4, 0xab84, 0x4d31, { 0xa1, 0xb2, 0x18, 0x1e, 0x03, 0xb1, 0x07, 0x7a } }; SIZE sz = {}; RECT rc = { 0, 0, 200, 120 }; CHECK(svc(ss, VR, ID, (void **)&dc) == S_OK && dc->GetNativeVideoSize(&sz, 0) == S_OK && sz.cx == 640 && dc->SetVideoPosition(0, &rc) == S_OK);
    IMFClock *ck = 0; IMFPresentationClock *pk = 0; MFTIME now = 0; CHECK(ss->GetClock(&ck) == S_OK && ck->QueryInterface(__uuidof(IMFPresentationClock), (void **)&pk) == S_OK && pk->GetTime(&now) == S_OK && now >= 9000000); if (pk) pk->Release(); if (ck) ck->Release();
    HDC h = GetDC(w); int seen = 0; for (int k = 0; k < 40 && (seen <= 10 || pixel(h, 260, 180) != 0); k++) { Sleep(50); seen = 0; for (int i = 0; i < 20; i++) if (pixel(h, 5 + i * 9, 60) != 0) seen++; } CHECK(seen > 10 && pixel(h, 260, 180) == 0); ReleaseDC(w, h); CHECK(ss->Pause() == S_OK && next_event(ss, MESessionPaused) == S_OK && ss->Start(&zero, (PropVariantInit(&v), &v)) == S_OK && next_event(ss, MESessionStarted) == S_OK && next_event(ss, MESessionEnded) == S_OK);
    CHECK(ss->Close() == S_OK && next_event(ss, MESessionClosed) == S_OK && ss->Shutdown() == S_OK && ss->Pause() == MF_E_SHUTDOWN); if (dc) dc->Release(); settle(ss); CHECK(ss->Release() == 0); CHECK(tp->Release() == 0); pd->Release(); u->Release(); ms->Release(); rv->Release(); DestroyWindow(w); puts("MediaSession: xong");
}
// ---- kiểu hình ra, trộn 5.1, MP3 rời ----
static BYTE *grab(IMFSourceReader *r, DWORD st, DWORD *n, IMFSample **keep) { DWORD ix, fl; LONGLONG ts; IMFMediaBuffer *b = 0; BYTE *p = 0; *keep = 0; if (r->ReadSample(st, 0, &ix, &fl, &ts, keep) != S_OK || !*keep) return 0; (*keep)->ConvertToContiguousBuffer(&b); b->Lock(&p, 0, n); b->Release(); return p; }
static void formats(const WCHAR *url) { // YUY2, I420, IYUV, YV12 phải cùng một ảnh với NV12
    const GUID *f[5] = { &MFVideoFormat_NV12, &MFVideoFormat_I420, &MFVideoFormat_IYUV, &MFVideoFormat_YV12, &MFVideoFormat_YUY2 }; static BYTE ref[640 * 360 * 3 / 2]; IMFSourceReader *r = 0; IMFMediaType *m = 0; const int Y = 640 * 360, C = Y / 4; MFCreateSourceReaderFromURL(url, 0, &r); if (!r) return; MFCreateMediaType(&m); m->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    for (int i = 0; i < 5; i++) { PROPVARIANT v; PropVariantInit(&v); v.vt = VT_I8; r->SetCurrentPosition(GUID(), v); m->SetGUID(MF_MT_SUBTYPE, *f[i]); CHECK(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, m) == S_OK); DWORD n = 0; IMFSample *s; BYTE *p = grab(r, MF_SOURCE_READER_FIRST_VIDEO_STREAM, &n, &s); CHECK(p && n == (DWORD)(i < 4 ? Y * 3 / 2 : Y * 2)); if (!p) continue; if (!i) memcpy(ref, p, sizeof ref); int bad_ = 0;
        if (i && i < 4) { bad_ += memcmp(p, ref, Y) != 0; const BYTE *u = p + Y + (i == 3 ? C : 0), *w = p + Y + (i == 3 ? 0 : C); for (int k = 0; k < C; k++) bad_ += u[k] != ref[Y + k * 2] || w[k] != ref[Y + k * 2 + 1]; }
        if (i == 4) for (int y = 0; y < 360; y++) for (int x = 0; x < 640; x++) { bad_ += p[(y * 640 + x) * 2] != ref[y * 640 + x]; if (!(y & 1)) bad_ += abs(p[(y * 640 + (x & ~1)) * 2 + 1 + (x & 1) * 2] - ref[Y + y / 2 * 640 + x]) > 40; }
        CHECK(bad_ == 0); s->Release(); }
    m->Release(); r->Release(); puts("YUY2, I420, IYUV, YV12: khop NV12");
}
static void surround() { // WAV 5.1 trong bộ nhớ: mỗi kênh một tần số không đổi, đo hệ số sau khi trộn xuống hai kênh
    const int N = 9600; IStream *st = 0; CreateStreamOnHGlobal(0, TRUE, &st); struct { char r[4]; DWORD n; char w[8]; DWORD k; WAVEFORMATEXTENSIBLE f; char d[4]; DWORD b; } __attribute__((packed)) h = { { 'R','I','F','F' }, (DWORD)(60 + N * 12), { 'W','A','V','E','f','m','t',' ' }, 40, {}, { 'd','a','t','a' }, (DWORD)(N * 12) };
    h.f.Format = { WAVE_FORMAT_EXTENSIBLE, 6, 48000, 48000 * 12, 12, 16, 22 }; h.f.Samples.wValidBitsPerSample = 16; h.f.dwChannelMask = 0x3f; h.f.SubFormat = MFAudioFormat_PCM; st->Write(&h, sizeof h, 0); static short x[9600 * 6]; for (int i = 0; i < N; i++) for (int c = 0; c < 6; c++) x[i * 6 + c] = (short)lrint(6000 * sin(2 * 3.14159265358979 * (c + 1) * 500 * i / 48000)); st->Write(x, sizeof x, 0);
    IMFByteStream *y = 0; IMFSourceReader *r = 0; IMFMediaType *m = 0; LARGE_INTEGER z = {}; st->Seek(z, 0, 0); CHECK(fn<HRESULT (WINAPI *)(IStream *, IMFByteStream **)>("mfplat.dll", "MFCreateMFByteStreamOnStream")(st, &y) == S_OK && MFCreateSourceReaderFromByteStream(y, 0, &r) == S_OK); if (!r) return; MFCreateMediaType(&m); m->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); m->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float); m->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); CHECK(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, m) == S_OK);
    static float o[9600 * 2]; int at = 0; for (;;) { DWORD n = 0; IMFSample *s; BYTE *p = grab(r, MF_SOURCE_READER_FIRST_AUDIO_STREAM, &n, &s); if (!p) break; if (at + (int)n / 8 <= N) memcpy(o + at * 2, p, n); at += n / 8; s->Release(); } CHECK(at == N); double g[2][6];
    for (int e = 0; e < 2; e++) for (int c = 0; c < 6; c++) { double v = 0; for (int i = 0; i < N; i++) v += o[i * 2 + e] * sin(2 * 3.14159265358979 * (c + 1) * 500 * i / 48000); g[e][c] = v * 2 / N * 32768 / 6000; } // thứ tự: trái, phải, giữa, trầm, sau trái, sau phải
    printf("tron 5.1: trai %.3f %.3f %.3f %.3f %.3f %.3f\n", g[0][0], g[0][1], g[0][2], g[0][3], g[0][4], g[0][5]); CHECK(g[0][0] > 0.3 && fabs(g[0][1]) < 1e-3 && fabs(g[0][0] - g[1][1]) < 1e-3 && fabs(g[0][2] - g[1][2]) < 1e-3 && fabs(g[0][2] / g[0][0] - 0.7071) < 0.01 && fabs(g[0][4] / g[0][0] - 0.7071) < 0.01 && fabs(g[0][5]) < 1e-3 && fabs(g[0][4] - g[1][5]) < 1e-3); m->Release(); r->Release(); y->Release(); st->Release();
}
static void mp3(const WCHAR *url) { // khung MP3 thô qua bộ giải mã rời phải bằng SourceReader
    IMFSourceReader *r = 0, *q = 0; IMFMediaType *mt = 0, *m2 = 0; const DWORD A = MF_SOURCE_READER_FIRST_AUDIO_STREAM; CHECK(MFCreateSourceReaderFromURL(url, 0, &r) == S_OK && MFCreateSourceReaderFromURL(url, 0, &q) == S_OK); if (!r || !q) return; CHECK(r->GetNativeMediaType(A, 0, &mt) == S_OK && r->SetCurrentMediaType(A, 0, mt) == S_OK);
    IMFTransform *t = find(X_CAT_ADEC, MFMediaType_Audio, MFAudioFormat_MP3); if (!t) return; CHECK(t->SetInputType(0, mt, 0) == S_OK && pick(t, MFAudioFormat_PCM)); Out o = run(t, r, A, MFAudioFormat_PCM); t->Release(); mt->Release(); MFCreateMediaType(&m2); m2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); m2->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM); CHECK(q->SetCurrentMediaType(A, 0, m2) == S_OK); m2->Release();
    long long bytes = 0; DWORD n; IMFSample *s; unsigned long long h = 1469598103934665603ull; while (BYTE *p = grab(q, A, &n, &s)) { h = fnv(p, n, h); bytes += n; s->Release(); } printf("MFT MP3: %d mau, %lld byte, SourceReader %lld byte, khop %d\n", o.n, o.bytes, bytes, o.h == h); CHECK(o.n > 50 && o.bytes == bytes && o.h == h); r->Release(); q->Release();
}
static void fuzz() { // gói thuộc tính bị sửa byte: chỉ được trả lỗi, không được sập
    IMFAttributes *a = 0; UINT32 n = 0; BYTE b[512], z[512]; MFCreateAttributes(&a, 0); a->SetUINT32(MF_MT_INTERLACE_MODE, 3); a->SetString(MF_MT_MAJOR_TYPE, L"chao"); a->SetBlob(MF_MT_USER_DATA, (const UINT8 *)"abcdefgh", 8); a->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); fn<HRESULT (WINAPI *)(IMFAttributes *, UINT32 *)>("mfplat.dll", "MFGetAttributesAsBlobSize")(a, &n); fn<HRESULT (WINAPI *)(IMFAttributes *, BYTE *, UINT32)>("mfplat.dll", "MFGetAttributesAsBlob")(a, b, sizeof b); auto f = fn<HRESULT (WINAPI *)(IMFAttributes *, const BYTE *, UINT32)>("mfplat.dll", "MFInitAttributesFromBlob"); unsigned r = 1; int ok = 0;
    for (int i = 0; i < 2000; i++) { memcpy(z, b, n); for (int k = 0; k < 3; k++) { r = r * 1103515245 + 12345; z[(r >> 8) % n] = (BYTE)(r >> 20); } ok += f(a, z, (r >> 4) % 5 ? n : (r >> 10) % (n + 1)) == S_OK; } a->Release(); printf("goi thuoc tinh hong: 2000 luot, %d luot van doc duoc\n", ok);
}
int main(int argc, char **argv) {
    CoInitializeEx(0, COINIT_MULTITHREADED);
    CHECK(MFStartup(MF_VERSION, 0) == S_OK);
    IMFAttributes *a = 0; UINT32 u = 0; UINT64 q = 0; GUID g; WCHAR w[16]; UINT32 n = 0;
    CHECK(MFCreateAttributes(&a, 2) == S_OK);
    CHECK(a->SetUINT32(MF_MT_INTERLACE_MODE, 7) == S_OK && a->GetUINT32(MF_MT_INTERLACE_MODE, &u) == S_OK && u == 7);
    CHECK(MFSetAttributeSize(a, MF_MT_FRAME_SIZE, 640, 360) == S_OK && a->GetUINT64(MF_MT_FRAME_SIZE, &q) == S_OK && q == (640ull << 32 | 360));
    CHECK(a->GetUINT32(MF_MT_FRAME_SIZE, &u) == MF_E_INVALIDTYPE && a->GetGUID(MF_MT_SUBTYPE, &g) == MF_E_ATTRIBUTENOTFOUND);
    CHECK(a->SetString(MF_MT_SUBTYPE, L"chao") == S_OK && a->GetString(MF_MT_SUBTYPE, w, 16, &n) == S_OK && n == 4 && !wcscmp(w, L"chao"));
    CHECK(a->GetCount(&n) == S_OK && n == 3 && a->DeleteItem(MF_MT_SUBTYPE) == S_OK && a->GetCount(&n) == S_OK && n == 2);
    a->Release();
    IMFMediaBuffer *b = 0, *b2 = 0; IMFSample *s = 0; BYTE *p; DWORD mx, cu;
    CHECK(MFCreateMemoryBuffer(100, &b) == S_OK && b->Lock(&p, &mx, &cu) == S_OK && mx == 100 && cu == 0);
    memset(p, 5, 100); b->Unlock(); b->SetCurrentLength(60);
    CHECK(MFCreateSample(&s) == S_OK && s->AddBuffer(b) == S_OK && s->AddBuffer(b) == S_OK && s->GetTotalLength(&cu) == S_OK && cu == 120);
    CHECK(s->ConvertToContiguousBuffer(&b2) == S_OK && b2->GetCurrentLength(&cu) == S_OK && cu == 120);
    LONGLONG t; CHECK(s->GetSampleTime(&t) == MF_E_NO_SAMPLE_TIMESTAMP && s->SetSampleTime(9) == S_OK && s->GetSampleTime(&t) == S_OK && t == 9);
    b2->Release(); b->Release(); s->Release();
    Work wk; CHECK(MFPutWorkItem(MFASYNC_CALLBACK_QUEUE_STANDARD, &wk, 0) == S_OK && WaitForSingleObject(wk.ev, 5000) == WAIT_OBJECT_0);
    small(); surround(); fuzz();
    if (argc > 1) {
        WCHAR url[512]; MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, url, 512);
        IMFSourceReader *r = 0; IMFMediaType *mt = 0; CHECK(MFCreateSourceReaderFromURL(url, 0, &r) == S_OK);
        if (!r) return 1;
        PROPVARIANT v; PropVariantInit(&v); CHECK(r->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v) == S_OK && v.vt == VT_UI8);
        printf("dai %.3f giay\n", (double)v.uhVal.QuadPart / 1e7);
        CHECK(r->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &mt) == S_OK && mt->GetGUID(MF_MT_SUBTYPE, &g) == S_OK && g == MFVideoFormat_H264); mt->Release();
        CHECK(r->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 1, &mt) == MF_E_NO_MORE_TYPES);
        MFCreateMediaType(&mt); mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        CHECK(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, mt) == S_OK); mt->Release();
        MFCreateMediaType(&mt); mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        CHECK(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, mt) == S_OK); mt->Release();
        UINT32 W = 0, H = 0, R = 0, C = 0; CHECK(r->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &mt) == S_OK && MFGetAttributeSize(mt, MF_MT_FRAME_SIZE, &W, &H) == S_OK); mt->Release();
        CHECK(r->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &mt) == S_OK && mt->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &R) == S_OK && mt->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &C) == S_OK); mt->Release();
        int nv = 0, na = 0; long long ab = 0; unsigned long long hv = 1469598103934665603ull; DWORD ix, fl; bool order = true; LONGLONG last = -1; int eos = 0;
        while (eos < 100000) {
            s = 0; HRESULT hr = r->ReadSample(MF_SOURCE_READER_ANY_STREAM, 0, &ix, &fl, &t, &s);
            if (FAILED(hr) || fl & MF_SOURCE_READERF_ENDOFSTREAM) { CHECK(hr == S_OK); break; }
            if (!s) { eos++; continue; }
            s->ConvertToContiguousBuffer(&b); b->Lock(&p, 0, &cu);
            IMF2DBuffer *d2 = 0;
            if (b->QueryInterface(__uuidof(IMF2DBuffer), (void **)&d2) == S_OK) { LONG pi; d2->Lock2D(&p, &pi); CHECK(pi == (LONG)W * 4 && cu == W * H * 4); hv = fnv(p, cu, hv); nv++; if (t <= last) order = false; last = t; d2->Unlock2D(); d2->Release(); }
            else { na++; ab += cu; }
            b->Unlock(); b->Release(); s->Release();
        }
        printf("dong bo: %ux%u %d anh, ma %016llx; tieng %u Hz %u kenh %d mau %lld byte\n", W, H, nv, hv, R, C, na, ab);
        CHECK(order && nv > 0 && ab > 0);
        PropVariantInit(&v); v.vt = VT_I8; v.hVal.QuadPart = 20000000; CHECK(r->SetCurrentPosition(GUID(), v) == S_OK);
        s = 0; CHECK(r->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &ix, &fl, &t, &s) == S_OK && s && t > 19000000 && t <= 20000000);
        printf("tua toi 2.0 giay: anh o moc %.3f\n", t / 1e7); if (s) s->Release();
        r->Release();
        Reader cb; IMFByteStream *by = 0; MFCreateAttributes(&a, 1); a->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, &cb);
        CHECK(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, url, &by) == S_OK && MFCreateSourceReaderFromByteStream(by, a, &r) == S_OK);
        MFCreateMediaType(&mt); mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        CHECK(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, mt) == S_OK); mt->Release();
        cb.rd = r; CHECK(r->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, 0, 0, 0, 0) == S_OK);
        CHECK(WaitForSingleObject(cb.ev, 60000) == WAIT_OBJECT_0 && cb.end && cb.video == nv && cb.mono);
        printf("bat dong bo: %d anh NV12\n", cb.video);
        r->Release(); by->Release(); a->Release();
        transforms(url, nv);
        formats(url); directshow(url); d3d(url); session(url);
        if (argc > 2) { MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, url, 512); mp3(url); }
    }
    MFShutdown();
    printf(bad ? "mf: hong %d\n" : "mf: tot\n", bad);
    return bad != 0;
}
