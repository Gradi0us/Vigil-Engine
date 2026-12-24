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
        directshow(url);
    }
    MFShutdown();
    printf(bad ? "mf: hong %d\n" : "mf: tot\n", bad);
    return bad != 0;
}
