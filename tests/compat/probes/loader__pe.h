// Dùng chung cho các bộ dò khu loader: in kết quả, thư mục tạm, và dựng một DLL nhỏ ngay lúc chạy
// (đúng kiến trúc của bộ dò) để thử bảng xuất, bảng nhập, tài nguyên và tệp hỏng mà không cần .rc.
#pragma once

// Được: chỉ in 1 (mã lỗi sau một lời gọi thành công không có nghĩa). Không được: in cả mã lỗi.
#define L_OK(name, expr) do { SetLastError(P_UNSET); int ok_ = (expr) != 0; DWORD e_ = GetLastError(); \
    if (ok_) printf("%s = 1\n", name); else if (e_ == P_UNSET) printf("%s = 0 | -\n", name); else printf("%s = 0 | %lu\n", name, (unsigned long)e_); } while (0)

static const char *l_base(const char *path) {
    const char *b = path;
    for (; *path; path++) if (*path == '\\' || *path == '/') b = path + 1;
    return b;
}
// Tên tệp của một module, viết thường
static const char *l_modname(HMODULE m) {
    static char out[MAX_PATH]; char full[1024]; DWORD n = m ? GetModuleFileNameA(m, full, sizeof full) : 0;
    if (!n || n >= sizeof full) return "(none)";
    strncpy(out, l_base(full), sizeof out - 1); out[sizeof out - 1] = 0;
    CharLowerA(out);
    return out;
}
#pragma comment(lib, "user32.lib")
static void l_exedir(char *out, size_t cap) { // có dấu \ ở cuối
    char full[1024]; GetModuleFileNameA(NULL, full, sizeof full);
    char *b = (char *)l_base(full); *b = 0;
    strncpy(out, full, cap - 1); out[cap - 1] = 0;
}
static void l_tmp(char *out, size_t cap, const char *tag) { // có dấu \ ở cuối
    char t[MAX_PATH]; GetTempPathA(sizeof t, t);
    _snprintf(out, cap, "%sVigilProbeLoader_%s", t, tag); out[cap - 1] = 0;
    CreateDirectoryA(out, NULL);
    strncat(out, "\\", cap - strlen(out) - 1);
}
static void l_join(char *out, size_t cap, const char *dir, const char *file) { _snprintf(out, cap, "%s%s", dir, file); out[cap - 1] = 0; }
static int l_write(const char *path, const void *data, size_t n) {
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); DWORD w = 0;
    if (f == INVALID_HANDLE_VALUE) return 0;
    BOOL ok = WriteFile(f, data, (DWORD)n, &w, NULL); CloseHandle(f);
    return ok && w == n;
}

// ---- dựng DLL. Bộ nhớ: đầu tệp 0, .text 0x1000, .data 0x2000 (8 KB), .rsrc 0x4000 (8 KB).
// Trên đĩa đầu tệp dài 0x400, các phần nối liền ngay sau: vị trí trong tệp = RVA - 0xC00.
enum { PB_TEXT = 0x1000, PB_DATA = 0x2000, PB_RSRC = 0x4000, PB_SIZE = 0x6000 };
typedef struct { unsigned char img[PB_SIZE]; DWORD text, data, rsrc, imports; IMAGE_IMPORT_DESCRIPTOR imp[8]; } PB;
typedef struct { const char *name, *forward; DWORD value; } PBExport; // forward khác NULL: chuyển tiếp; không thì hàm trả về value
typedef struct { const wchar_t *type, *name; WORD lang; const void *data; DWORD size; } PBRes; // đã xếp thứ tự như Windows đòi

static IMAGE_NT_HEADERS *pb_nt(PB *p) { return (IMAGE_NT_HEADERS *)(p->img + 0x80); }
static DWORD pb_put(PB *p, const void *s, DWORD n) { // chép vào .data, thẳng hàng 8
    DWORD at = p->data; memcpy(p->img + at, s, n); p->data = (at + n + 7) & ~7u; return at;
}
static DWORD pb_zero(PB *p, DWORD n) { DWORD at = p->data; p->data = (at + n + 7) & ~7u; return at; }
static DWORD pb_str(PB *p, const char *s) { return pb_put(p, s, (DWORD)strlen(s) + 1); }
static DWORD pb_code(PB *p, const void *s, DWORD n) { DWORD at = p->text; memcpy(p->img + at, s, n); p->text = (at + n + 15) & ~15u; return at; }
static void pb_init(PB *p) {
    static const DWORD chars[3] = { 0x60000020, 0xC0000040, 0x40000040 }, va[4] = { PB_TEXT, PB_DATA, PB_RSRC, PB_SIZE };
    static const char *const names[3] = { ".text", ".data", ".rsrc" };
    memset(p, 0, sizeof *p); p->text = PB_TEXT; p->data = PB_DATA; p->rsrc = PB_RSRC;
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)p->img; d->e_magic = IMAGE_DOS_SIGNATURE; d->e_lfanew = 0x80; d->e_cparhdr = 4;
    IMAGE_NT_HEADERS *nt = pb_nt(p); nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.NumberOfSections = 3; nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER); nt->FileHeader.TimeDateStamp = 0x5f000000;
#ifdef _WIN64
    static const unsigned char entry[] = { 0xb8, 1, 0, 0, 0, 0xc3 };
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64; nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC; nt->OptionalHeader.ImageBase = 0x180000000ull;
#else
    static const unsigned char entry[] = { 0xb8, 1, 0, 0, 0, 0xc2, 12, 0 };
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386; nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_32BIT_MACHINE;
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC; nt->OptionalHeader.ImageBase = 0x10000000; nt->OptionalHeader.BaseOfData = PB_DATA;
#endif
    nt->OptionalHeader.MajorLinkerVersion = 14; nt->OptionalHeader.SizeOfCode = 0x1000; nt->OptionalHeader.SizeOfInitializedData = 0x4000; nt->OptionalHeader.BaseOfCode = PB_TEXT;
    nt->OptionalHeader.SectionAlignment = 0x1000; nt->OptionalHeader.FileAlignment = 0x200;
    nt->OptionalHeader.MajorOperatingSystemVersion = 6; nt->OptionalHeader.MajorSubsystemVersion = 6;
    nt->OptionalHeader.SizeOfImage = PB_SIZE; nt->OptionalHeader.SizeOfHeaders = 0x400; nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_NX_COMPAT | IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE;
    nt->OptionalHeader.SizeOfStackReserve = 0x100000; nt->OptionalHeader.SizeOfStackCommit = 0x1000; nt->OptionalHeader.SizeOfHeapReserve = 0x100000; nt->OptionalHeader.SizeOfHeapCommit = 0x1000;
    nt->OptionalHeader.NumberOfRvaAndSizes = 16;
    nt->OptionalHeader.AddressOfEntryPoint = pb_code(p, entry, sizeof entry);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < 3; i++) {
        memcpy(s[i].Name, names[i], strlen(names[i])); s[i].VirtualAddress = va[i]; s[i].Misc.VirtualSize = s[i].SizeOfRawData = va[i + 1] - va[i];
        s[i].PointerToRawData = va[i] - 0xC00; s[i].Characteristics = chars[i];
    }
}
static void pb_dir(PB *p, int k, DWORD rva, DWORD size) { pb_nt(p)->OptionalHeader.DataDirectory[k].VirtualAddress = rva; pb_nt(p)->OptionalHeader.DataDirectory[k].Size = size; }
// Hàm thứ i có số base + i. name NULL: chỉ gọi được bằng số. Tên phải theo thứ tự byte tăng dần.
static void pb_exports(PB *p, const char *dll, DWORD base, const PBExport *e, int n) {
    DWORD start = pb_zero(p, sizeof(IMAGE_EXPORT_DIRECTORY)), fn = pb_zero(p, 4 * n), nm = pb_zero(p, 4 * n), od = pb_zero(p, 2 * n), named = 0, name = pb_str(p, dll);
    for (int i = 0; i < n; i++) {
        DWORD at;
        if (e[i].forward) at = pb_str(p, e[i].forward);
        else { unsigned char c[6] = { 0xb8, 0, 0, 0, 0, 0xc3 }; memcpy(c + 1, &e[i].value, 4); at = pb_code(p, c, 6); }
        ((DWORD *)(p->img + fn))[i] = at;
        if (e[i].name) { ((DWORD *)(p->img + nm))[named] = pb_str(p, e[i].name); ((WORD *)(p->img + od))[named++] = (WORD)i; }
    }
    IMAGE_EXPORT_DIRECTORY *x = (IMAGE_EXPORT_DIRECTORY *)(p->img + start);
    x->Name = name; x->Base = base; x->NumberOfFunctions = n; x->NumberOfNames = named; x->AddressOfFunctions = fn; x->AddressOfNames = nm; x->AddressOfNameOrdinals = od;
    pb_dir(p, IMAGE_DIRECTORY_ENTRY_EXPORT, start, p->data - start);
}
static void pb_import(PB *p, const char *dll, const char *fn, WORD ordinal) { // fn NULL: nhập theo số. Trả về qua p->imp
    ULONG_PTR t[2] = { 0, 0 };
    if (fn) { unsigned char h[128] = { 0 }; strcpy((char *)h + 2, fn); t[0] = pb_put(p, h, (DWORD)strlen(fn) + 3); }
    else t[0] = IMAGE_ORDINAL_FLAG | ordinal;
    IMAGE_IMPORT_DESCRIPTOR *d = &p->imp[p->imports++];
    d->OriginalFirstThunk = pb_put(p, t, sizeof t); d->FirstThunk = pb_put(p, t, sizeof t); d->Name = pb_str(p, dll);
}
static DWORD pb_ralloc(PB *p, DWORD n) { DWORD at = p->rsrc; p->rsrc = (at + n + 3) & ~3u; return at - PB_RSRC; }
static int pb_same(const wchar_t *a, const wchar_t *b) { return IS_INTRESOURCE(a) || IS_INTRESOURCE(b) ? a == b : !wcscmp(a, b); }
static void pb_entry(PB *p, DWORD dir, const wchar_t *name, DWORD to) { // thêm một mục vào thư mục tài nguyên
    IMAGE_RESOURCE_DIRECTORY *d = (IMAGE_RESOURCE_DIRECTORY *)(p->img + PB_RSRC + dir);
    DWORD *e = (DWORD *)(d + 1) + 2 * (d->NumberOfNamedEntries + d->NumberOfIdEntries);
    if (IS_INTRESOURCE(name)) { e[0] = (DWORD)(ULONG_PTR)name; d->NumberOfIdEntries++; }
    else { WORD n = (WORD)wcslen(name); DWORD at = pb_ralloc(p, 2 + 2 * n); memcpy(p->img + PB_RSRC + at, &n, 2); memcpy(p->img + PB_RSRC + at + 2, name, 2 * n); e[0] = 0x80000000u | at; d->NumberOfNamedEntries++; }
    e[1] = to;
}
static void pb_resources(PB *p, const PBRes *r, int n) {
    DWORD root = pb_ralloc(p, 16 + 8 * n);
    for (int i = 0; i < n;) {
        int j = i; while (j < n && pb_same(r[j].type, r[i].type)) j++;
        DWORD td = pb_ralloc(p, 16 + 8 * (j - i)); pb_entry(p, root, r[i].type, 0x80000000u | td);
        while (i < j) {
            int k = i; while (k < j && pb_same(r[k].name, r[i].name)) k++;
            DWORD nd = pb_ralloc(p, 16 + 8 * (k - i)); pb_entry(p, td, r[i].name, 0x80000000u | nd);
            for (; i < k; i++) {
                DWORD leaf = pb_ralloc(p, 16), at = pb_ralloc(p, r[i].size), v[4] = { PB_RSRC + at, r[i].size, 0, 0 };
                memcpy(p->img + PB_RSRC + at, r[i].data, r[i].size); memcpy(p->img + PB_RSRC + leaf, v, 16);
                pb_entry(p, nd, MAKEINTRESOURCEW(r[i].lang), leaf);
            }
        }
    }
    pb_dir(p, IMAGE_DIRECTORY_ENTRY_RESOURCE, PB_RSRC, p->rsrc - PB_RSRC);
}
static int pb_write(PB *p, const char *path) {
    static unsigned char f[PB_SIZE];
    if (p->imports) { DWORD n = (p->imports + 1) * (DWORD)sizeof(IMAGE_IMPORT_DESCRIPTOR); pb_dir(p, IMAGE_DIRECTORY_ENTRY_IMPORT, pb_put(p, p->imp, n), n); }
    memcpy(f, p->img, 0x400); memcpy(f + 0x400, p->img + PB_TEXT, PB_SIZE - PB_TEXT);
    return l_write(path, f, PB_SIZE - 0xC00);
}
// Một DLL chỉ có hàm "id" trả về số cho trước: biết ngay bản ở thư mục nào đã được nạp
static int pb_id_dll(const char *path, DWORD id) {
    static PB p; PBExport e = { "id", NULL, 0 }; e.value = id;
    pb_init(&p); pb_exports(&p, "vpid.dll", 1, &e, 1);
    return pb_write(&p, path);
}
static int l_id(HMODULE m) { int (*f)(void) = m ? (int (*)(void))GetProcAddress(m, "id") : NULL; return f ? f() : -1; }
