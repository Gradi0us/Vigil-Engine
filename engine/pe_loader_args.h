// Shared Win32 checks that precede the architecture-specific loader.
#pragma once
// PE32 shares the process search policy with PE32+. Only the PE32 loader
// may map the selected file. Native fallback must never launch a guest DLL.
bool pe_find_dll32(const char *file, const char *app_path, const char *first,
                   u32 flags, bool (*accept)(const char *), char *host, size_t cap);
bool pe_search_system(u32 flags);
Module *pe_builtin_fallback(const char *file, u32 flags);

static inline bool pe_valid_module_query(u32 flags, u64 value) {
    // PIN and UNCHANGED_REFCOUNT conflict. NULL means the EXE only by name.
    return !(flags & ~7u) && (flags & 3) != 3 && (value || !(flags & 4));
}
static inline bool pe_valid_load_args(u64 reserved_file, u32 flags) {
    // AS_DATAFILE and AS_DATAFILE_EXCLUSIVE cannot be combined.
    return !reserved_file && !(flags & ~0xffffu) && (flags & 0x42) != 0x42;
}
static inline bool pe_full_dll_name(const char *s) {
    if (s[0] == '\\' && s[1] == '\\') return true;
    return ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) &&
           s[1] == ':' && (s[2] == '\\' || s[2] == '/');
}
