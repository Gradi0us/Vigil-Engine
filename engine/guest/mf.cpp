// Phép thử Media Foundation: đọc phim và nhạc như một game làm. Tham số: tệp phim (có hình H.264, tiếng AAC). Không có tham số: chỉ thử đối tượng.
#include <initguid.h>
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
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
    }
    MFShutdown();
    printf(bad ? "mf: hong %d\n" : "mf: tot\n", bad);
    return bad != 0;
}
