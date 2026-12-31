// Exercise both D3D10 DLLs through the guest loader without a device or CRT.
#define COBJMACROS
#include <windows.h>
#include <d3d10.h>

typedef HRESULT (WINAPI *Preprocess)(LPCSTR, SIZE_T, LPCSTR, const D3D10_SHADER_MACRO *,
                                    LPD3D10INCLUDE, ID3D10Blob **, ID3D10Blob **);
static unsigned checks, errors;
static const char *library;

static void print(const char *s) {
    DWORD len = 0, written;
    while (s[len]) ++len;
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, len, &written, NULL) || written != len)
        ExitProcess(2);
}
static void number(unsigned n, unsigned base) {
    char buf[12], *p = buf + 11;
    *p = 0;
    do { *--p = "0123456789abcdef"[n % base]; n /= base; } while (n);
    print(p);
}
static void check(const char *what, DWORD got, DWORD expected, unsigned line) {
    ++checks;
    if (got == expected) return;
    ++errors;
    print("FAIL "); print(library); print(" line="); number(line, 10);
    print(" "); print(what); print(" got=0x"); number(got, 16);
    print(" expected=0x"); number(expected, 16); print("\r\n");
}
#define EXPECT(x, y) check(#x, (DWORD)(x), (DWORD)(y), __LINE__)

static int equal(const char *p, const char *q) {
    if (!p) return 0;
    while (*p && *p == *q) { ++p; ++q; }
    return *p == *q;
}

// Accept different whitespace and #line records. Bound all reads by the blob size.
static int contains(ID3D10Blob *blob, const char *word) {
    SIZE_T i, j, size;
    const char *p;
    if (!blob) return 0;
    p = (const char *)ID3D10Blob_GetBufferPointer(blob);
    size = ID3D10Blob_GetBufferSize(blob);
    if (!p || !size || size > 16384) return 0;
    for (i = 0; i < size && p[i]; ++i) {
        const char *q = word;
        for (j = i; j < size && *q; ++j) {
            if (p[j] == ' ' || p[j] == '\t' || p[j] == '\n' || p[j] == '\r') continue;
            if (p[j] != *q) break;
            ++q;
        }
        if (!*q) return 1;
    }
    return 0;
}
static void release(ID3D10Blob *blob) {
    if (blob) EXPECT(ID3D10Blob_Release(blob), 0);
}

static const char header[] = "#define PICK(v) float4(v, 3, 5, 7)\n";
static unsigned opened, closed;
static HRESULT STDMETHODCALLTYPE open_file(ID3DInclude *self, D3D_INCLUDE_TYPE type,
        LPCSTR name, LPCVOID parent, LPCVOID *data, UINT *bytes) {
    (void)self;
    (void)parent;
    ++opened;
    if (type != D3D_INCLUDE_LOCAL || !equal(name, "palette.hlsli")) return E_FAIL;
    *data = header;
    *bytes = sizeof(header) - 1;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE close_file(ID3DInclude *self, LPCVOID data) {
    (void)self;
    ++closed;
    EXPECT(data == header, 1);
    return S_OK;
}
static ID3DIncludeVtbl methods = {open_file, close_file};
static ID3DInclude includes = {&methods};

static void expand(Preprocess pp) {
    static const D3D10_SHADER_MACRO defs[] = {{"LAYER", "2"}, {"RED", "11"}, {NULL, NULL}};
    static const char src[] =
        "#if LAYER == 2\n"
        "#include \"palette.hlsli\"\n"
        "float4 main() : SV_Target { return PICK(RED); }\n"
        "#else\n#error rejected_branch\n#endif\n";
    static const char bounded[] = "float small = 17;\n#error past_end\n";
    ID3D10Blob *text = NULL, *diag = NULL;
    HRESULT hr;
    opened = closed = 0;
    hr = pp(src, sizeof(src) - 1, "case.hlsl", defs, &includes, &text, &diag);
    EXPECT(hr, S_OK);
    EXPECT(opened, 1);
    EXPECT(closed, 1);
    EXPECT(contains(text, "float4main():SV_Target{returnfloat4(11,3,5,7);}"), 1);
    EXPECT(contains(text, "PICK"), 0);
    EXPECT(diag == NULL, 1);
    release(text);
    release(diag);
    text = NULL;
    hr = pp(bounded, sizeof("float small = 17;\n") - 1, NULL, NULL, NULL, &text, NULL);
    EXPECT(hr, S_OK);
    EXPECT(contains(text, "floatsmall=17;"), 1);
    EXPECT(contains(text, "past_end"), 0);
    release(text);
}
static void reject(Preprocess pp, LPCSTR src, SIZE_T size, ID3DInclude *inc, LPCSTR detail) {
    ID3D10Blob *text = NULL, *diag = NULL;
    HRESULT hr;
    opened = closed = 0;
    hr = pp(src, size, "case.hlsl", NULL, inc, &text, &diag);
    EXPECT(hr, E_FAIL);
    EXPECT(text == NULL, 1);
    EXPECT(contains(diag, "case.hlsl"), 1);
    if (detail) {
        EXPECT(contains(diag, detail), 1);
        if (inc) EXPECT(contains(diag, "X1507"), 1);
    } else {
        // A null handler and a failed Open have different diagnostics on Windows.
        print(library); print(" no_handler mentions_file=");
        number(contains(diag, "missing.hlsli"), 10); print("\r\n");
    }
    EXPECT(opened, inc != NULL);
    EXPECT(closed, 0);
    release(text);
    release(diag);
}
static void run(const char *dll) {
    static const char missing[] = "#include \"missing.hlsli\"\n";
    static const char stopped[] = "#error deliberate_stop\n";
    HMODULE module = LoadLibraryA(dll);
    Preprocess pp;
    library = dll;
    EXPECT(module != NULL, 1);
    if (!module) return;
    pp = (Preprocess)(void *)GetProcAddress(module, "D3D10PreprocessShader");
    EXPECT(pp != NULL, 1);
    if (pp) {
        expand(pp);
        reject(pp, missing, sizeof(missing) - 1, NULL, NULL);
        reject(pp, missing, sizeof(missing) - 1, &includes, "missing.hlsli");
        reject(pp, stopped, sizeof(stopped) - 1, NULL, "deliberate_stop");
    }
    FreeLibrary(module);
}
void __cdecl start(void) {
    run("d3d10.dll");
    run("d3d10_1.dll");
    print("QA HLSL checks="); number(checks, 10);
    print(" errors="); number(errors, 10); print("\r\n");
    ExitProcess(errors != 0);
}
