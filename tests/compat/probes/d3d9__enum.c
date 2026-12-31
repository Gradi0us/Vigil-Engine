// d3d9.dll: tạo IDirect3D9/9Ex, liệt kê bộ hiển thị và chế độ, CheckDevice*, hàm xuất, D3DPERF. Không cần thiết bị.
#include "d3d9__common.h"

static void create(void) {
    static const UINT ver[] = { 0, 9, 30, 31, 32, 33, 220, 32 | 0x80000000u, 31 | 0x80000000u }; int k; IDirect3D9 *o; IUnknown *q;
    for (k = 0; k < (int)(sizeof ver / sizeof *ver); k++) { o = Direct3DCreate9(ver[k]); P_NUM(N("create9_%x", ver[k]), o != NULL); if (o) C0(o, Release); }
    o = Direct3DCreate9(D3D_SDK_VERSION); if (!o) { P_SKIP("d3d9_object"); return; }
    P_NUM("d3d_addref", C0(o, AddRef)); P_NUM("d3d_release", C0(o, Release));
    P_HR("qi_unknown", C(o, QueryInterface, &IID_IUnknown, (void **)&q)); if (q) { P_NUM("qi_unknown_same", (void *)q == (void *)o); C0(q, Release); }
    q = NULL; P_HR("qi_d3d9", C(o, QueryInterface, &IID_IDirect3D9, (void **)&q)); if (q) C0(q, Release);
    q = (IUnknown *)1; P_HR("qi_9ex_from_plain", C(o, QueryInterface, &IID_IDirect3D9Ex, (void **)&q)); P_NUM("qi_9ex_from_plain_null", q == NULL); if (q && q != (IUnknown *)1) C0(q, Release);
    q = (IUnknown *)1; P_HR("qi_device_from_d3d", C(o, QueryInterface, &IID_IDirect3DDevice9, (void **)&q)); P_NUM("qi_device_from_d3d_null", q == NULL);
    P_NUM("d3d_last_release", C0(o, Release));
    { IDirect3D9 *a = Direct3DCreate9(32), *b = Direct3DCreate9(32); P_NUM("two_objects_differ", a != b); if (a) C0(a, Release); if (b) C0(b, Release); }
}

static void create_ex(void) {
    IDirect3D9Ex *o = NULL; IUnknown *q = NULL; HRESULT h = Direct3DCreate9Ex(D3D_SDK_VERSION, &o); P_HR("create9ex", h); if (h < 0 || !o) return;
    P_HR("ex_qi_9ex", C(o, QueryInterface, &IID_IDirect3D9Ex, (void **)&q)); if (q) C0(q, Release); q = NULL;
    P_HR("ex_qi_9", C(o, QueryInterface, &IID_IDirect3D9, (void **)&q)); if (q) C0(q, Release);
    if (C0(o, GetAdapterCount) > 0) {
        LUID id; D3DDISPLAYMODEEX m; D3DDISPLAYMODEFILTER f; D3DDISPLAYROTATION rot = (D3DDISPLAYROTATION)99; UINT n;
        memset(&id, 0, sizeof id); P_HR("ex_luid", C(o, GetAdapterLUID, 0, &id)); P_NUM("ex_luid_nonzero", id.LowPart || id.HighPart); P_HR("ex_luid_bad_adapter", C(o, GetAdapterLUID, 99, &id));
        memset(&m, 0, sizeof m); m.Size = sizeof m; P_HR("ex_mode", C(o, GetAdapterDisplayModeEx, 0, &m, &rot)); P_NUM("ex_mode_format", m.Format); P_NUM("ex_mode_size", m.Size); P_NUM("ex_mode_scan", m.ScanLineOrdering); P_NUM("ex_mode_rotation", rot); P_NUM("ex_mode_matches_screen", m.Width == (UINT)GetSystemMetrics(SM_CXSCREEN) && m.Height == (UINT)GetSystemMetrics(SM_CYSCREEN));
        memset(&m, 0, sizeof m); P_HR("ex_mode_size0", C(o, GetAdapterDisplayModeEx, 0, &m, NULL));
        f.Size = sizeof f; f.Format = D3DFMT_X8R8G8B8; f.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE; n = C(o, GetAdapterModeCountEx, 0, &f); P_NUM("ex_mode_count_positive", n > 0);
        f.Format = D3DFMT_A8R8G8B8; P_NUM("ex_mode_count_argb", C(o, GetAdapterModeCountEx, 0, &f) > 0); f.Format = D3DFMT_X8R8G8B8; f.ScanLineOrdering = D3DSCANLINEORDERING_INTERLACED; P_NUM("ex_mode_count_interlaced", C(o, GetAdapterModeCountEx, 0, &f) > 0);
        f.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE; memset(&m, 0, sizeof m); m.Size = sizeof m; P_HR("ex_enum_first", C(o, EnumAdapterModesEx, 0, &f, 0, &m)); P_NUM("ex_enum_first_ok", m.Width >= 320 && m.Height >= 200); P_NUM("ex_enum_first_format", m.Format); P_HR("ex_enum_past_end", C(o, EnumAdapterModesEx, 0, &f, n, &m));
    } else P_SKIP("ex_adapter");
    P_NUM("ex_last_release", C0(o, Release));
}

static void adapters(void) {
    IDirect3D9 *o = Direct3DCreate9(D3D_SDK_VERSION); D3DADAPTER_IDENTIFIER9 a; D3DDISPLAYMODE m, p; UINT n, k; int asc = 1, w640 = 0, w800 = 0, w1024 = 0, w1280 = 0, cur = 0, fmtok = 1, hz = 1, few = 0; HMONITOR mon; MONITORINFO mi; POINT z = { 0, 0 };
    static const struct { const char *n; D3DFORMAT f; } df[] = { { "x8r8g8b8", D3DFMT_X8R8G8B8 }, { "a8r8g8b8", D3DFMT_A8R8G8B8 }, { "r5g6b5", D3DFMT_R5G6B5 }, { "x1r5g5b5", D3DFMT_X1R5G5B5 }, { "a2r10g10b10", D3DFMT_A2R10G10B10 }, { "r8g8b8", D3DFMT_R8G8B8 }, { "unknown", D3DFMT_UNKNOWN }, { "p8", D3DFMT_P8 } };
    if (!o || !C0(o, GetAdapterCount)) { P_SKIP("adapters"); if (o) C0(o, Release); return; }
    n = C0(o, GetAdapterCount); P_NUM("adapter_count_positive", n > 0);
    memset(&a, 0xcc, sizeof a); P_HR("ident", C(o, GetAdapterIdentifier, 0, 0, &a)); P_NUM("ident_driver_text", a.Driver[0] != 0); P_NUM("ident_desc_text", a.Description[0] != 0); P_NUM("ident_device_name", !strncmp(a.DeviceName, "\\\\.\\DISPLAY", 11)); P_NUM("ident_guid_set", a.DeviceIdentifier.Data1 || a.DeviceIdentifier.Data2); P_NUM("ident_version_set", a.DriverVersion.QuadPart != 0);
    P_HR("ident_bad_adapter", C(o, GetAdapterIdentifier, n, 0, &a));
    P_NUM("ident_driver_dll_suffix", strlen(a.Driver) > 4 && !_stricmp(a.Driver + strlen(a.Driver) - 4, ".dll"));
    for (k = 0; k < sizeof df / sizeof *df; k++) { P_NUM(N("mode_count_%s", df[k].n), C(o, GetAdapterModeCount, 0, df[k].f) > 0); memset(&m, 0, sizeof m); P_HR(N("enum_mode0_%s", df[k].n), C(o, EnumAdapterModes, 0, df[k].f, 0, &m)); P_NUM(N("enum_mode0_format_%s", df[k].n), m.Format); }
    P_NUM("mode_count_bad_adapter", C(o, GetAdapterModeCount, n, D3DFMT_X8R8G8B8));
    memset(&p, 0, sizeof p); n = C(o, GetAdapterModeCount, 0, D3DFMT_X8R8G8B8);
    for (k = 0; k < n; k++) { if (C(o, EnumAdapterModes, 0, D3DFMT_X8R8G8B8, k, &m) < 0) break; if (m.Width < p.Width || (m.Width == p.Width && m.Height < p.Height)) asc = 0; w640 |= m.Width == 640 && m.Height == 480; w800 |= m.Width == 800 && m.Height == 600; w1024 |= m.Width == 1024 && m.Height == 768; w1280 |= m.Width == 1280 && m.Height == 720; fmtok &= m.Format == D3DFMT_X8R8G8B8; hz &= m.RefreshRate < 1000; cur |= m.Width == (UINT)GetSystemMetrics(SM_CXSCREEN) && m.Height == (UINT)GetSystemMetrics(SM_CYSCREEN); p = m; }
    few = k == n; P_NUM("modes_all_enumerate", few); P_NUM("modes_ascending", asc); P_NUM("modes_have_640x480", w640); P_NUM("modes_have_800x600", w800); P_NUM("modes_have_1024x768", w1024); P_NUM("modes_have_1280x720", w1280); P_NUM("modes_have_current", cur); P_NUM("modes_format_same", fmtok); P_NUM("modes_hz_sane", hz);
    P_HR("enum_past_end", C(o, EnumAdapterModes, 0, D3DFMT_X8R8G8B8, n, &m)); P_HR("enum_bad_adapter", C(o, EnumAdapterModes, 77, D3DFMT_X8R8G8B8, 0, &m));
    P_HR("display_mode", C(o, GetAdapterDisplayMode, 0, &m)); P_NUM("display_mode_format", m.Format); P_NUM("display_mode_size", m.Width == (UINT)GetSystemMetrics(SM_CXSCREEN) && m.Height == (UINT)GetSystemMetrics(SM_CYSCREEN)); P_HR("display_mode_bad_adapter", C(o, GetAdapterDisplayMode, 77, &m));
    mon = C(o, GetAdapterMonitor, 0); mi.cbSize = sizeof mi; P_NUM("monitor_valid", GetMonitorInfoA(mon, &mi)); P_NUM("monitor_is_primary", mon == MonitorFromPoint(z, MONITOR_DEFAULTTOPRIMARY)); P_NUM("monitor_bad_adapter", C(o, GetAdapterMonitor, 77) != NULL);
    P_NUM("adapters_last_release", C0(o, Release));
}

static void checks(void) {
    IDirect3D9 *o = Direct3DCreate9(D3D_SDK_VERSION); int a, b, k; D3DCAPS9 c; DWORD q;
    static const struct { const char *n; D3DFORMAT f; } df[] = { { "x8", D3DFMT_X8R8G8B8 }, { "a8", D3DFMT_A8R8G8B8 }, { "565", D3DFMT_R5G6B5 }, { "x1555", D3DFMT_X1R5G5B5 }, { "a1555", D3DFMT_A1R5G5B5 }, { "a2r10", D3DFMT_A2R10G10B10 }, { "unk", D3DFMT_UNKNOWN }, { "dxt1", D3DFMT_DXT1 } };
    static const struct { const char *n; D3DFORMAT f; DWORD us; D3DRESOURCETYPE t; } cf[] = {
        { "tex_argb", D3DFMT_A8R8G8B8, 0, D3DRTYPE_TEXTURE }, { "tex_dxt1", D3DFMT_DXT1, 0, D3DRTYPE_TEXTURE }, { "tex_dxt2", D3DFMT_DXT2, 0, D3DRTYPE_TEXTURE }, { "tex_dxt3", D3DFMT_DXT3, 0, D3DRTYPE_TEXTURE }, { "tex_dxt5", D3DFMT_DXT5, 0, D3DRTYPE_TEXTURE }, { "tex_l8", D3DFMT_L8, 0, D3DRTYPE_TEXTURE }, { "tex_a8", D3DFMT_A8, 0, D3DRTYPE_TEXTURE }, { "tex_a8l8", D3DFMT_A8L8, 0, D3DRTYPE_TEXTURE },
        { "tex_565", D3DFMT_R5G6B5, 0, D3DRTYPE_TEXTURE }, { "tex_4444", D3DFMT_A4R4G4B4, 0, D3DRTYPE_TEXTURE }, { "tex_1555", D3DFMT_A1R5G5B5, 0, D3DRTYPE_TEXTURE }, { "tex_v8u8", D3DFMT_V8U8, 0, D3DRTYPE_TEXTURE }, { "tex_rgb24", D3DFMT_R8G8B8, 0, D3DRTYPE_TEXTURE }, { "tex_unknown", D3DFMT_UNKNOWN, 0, D3DRTYPE_TEXTURE },
        { "rt_argb", D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE }, { "rt_r32f", D3DFMT_R32F, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE }, { "rt_16f", D3DFMT_A16B16G16R16F, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE }, { "rt_dxt1", D3DFMT_DXT1, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE }, { "rt_l8", D3DFMT_L8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE }, { "rt_surf_x8", D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE },
        { "ds_d24s8", D3DFMT_D24S8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE }, { "ds_d16", D3DFMT_D16, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE }, { "ds_argb", D3DFMT_A8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE }, { "ds_usage_none", D3DFMT_D24S8, 0, D3DRTYPE_SURFACE }, { "cube_argb", D3DFMT_A8R8G8B8, 0, D3DRTYPE_CUBETEXTURE }, { "vol_argb", D3DFMT_A8R8G8B8, 0, D3DRTYPE_VOLUMETEXTURE },
        { "autogen_argb", D3DFMT_A8R8G8B8, D3DUSAGE_AUTOGENMIPMAP, D3DRTYPE_TEXTURE }, { "dynamic_argb", D3DFMT_A8R8G8B8, D3DUSAGE_DYNAMIC, D3DRTYPE_TEXTURE }, { "filter_argb", D3DFMT_A8R8G8B8, D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE }, { "srgbread_argb", D3DFMT_A8R8G8B8, D3DUSAGE_QUERY_SRGBREAD, D3DRTYPE_TEXTURE }, { "srgbwrite_argb", D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_SRGBWRITE, D3DRTYPE_TEXTURE }, { "blend_argb", D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING, D3DRTYPE_TEXTURE }, { "vb_index16", D3DFMT_INDEX16, 0, D3DRTYPE_INDEXBUFFER }, { "rt_and_ds", D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE } };
    if (!o || !C0(o, GetAdapterCount)) { P_SKIP("checks"); if (o) C0(o, Release); return; }
    P_HR("type_bad_adapter", C(o, CheckDeviceType, 77, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE)); P_HR("type_bad_devtype", C(o, CheckDeviceType, 0, (D3DDEVTYPE)9, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE)); P_HR("format_bad_adapter", C(o, CheckDeviceFormat, 77, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8)); P_HR("caps_bad_adapter", C(o, GetDeviceCaps, 77, D3DDEVTYPE_HAL, &c)); P_HR("type_ref", C(o, CheckDeviceType, 0, D3DDEVTYPE_REF, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE)); P_HR("type_sw", C(o, CheckDeviceType, 0, D3DDEVTYPE_SW, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE));
    if (C(o, CheckDeviceType, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE) < 0) { P_SKIP("checks_hal"); C0(o, Release); return; }
    for (a = 0; a < 6; a++) for (b = 0; b < 8; b++) { P_HR(N("type_win_%s_%s", df[a].n, df[b].n), C(o, CheckDeviceType, 0, D3DDEVTYPE_HAL, df[a].f, df[b].f, TRUE)); if (df[a].f == D3DFMT_X8R8G8B8) P_HR(N("type_full_%s_%s", df[a].n, df[b].n), C(o, CheckDeviceType, 0, D3DDEVTYPE_HAL, df[a].f, df[b].f, FALSE)); }
    for (k = 0; k < (int)(sizeof cf / sizeof *cf); k++) P_HR(N("format_%s", cf[k].n), C(o, CheckDeviceFormat, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, cf[k].us, cf[k].t, cf[k].f));
    P_HR("format_adapter_unknown", C(o, CheckDeviceFormat, 0, D3DDEVTYPE_HAL, D3DFMT_UNKNOWN, 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8)); P_HR("format_adapter_argb", C(o, CheckDeviceFormat, 0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8));
    q = 77; P_HR("ms_none", C(o, CheckDeviceMultiSampleType, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, D3DMULTISAMPLE_NONE, &q)); P_NUM("ms_none_levels", q); P_HR("ms_null_quality", C(o, CheckDeviceMultiSampleType, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, D3DMULTISAMPLE_NONE, NULL)); P_HR("ms_17", C(o, CheckDeviceMultiSampleType, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, (D3DMULTISAMPLE_TYPE)17, &q)); P_HR("ms_dxt1", C(o, CheckDeviceMultiSampleType, 0, D3DDEVTYPE_HAL, D3DFMT_DXT1, TRUE, D3DMULTISAMPLE_4_SAMPLES, &q)); P_HR("ms_unknown", C(o, CheckDeviceMultiSampleType, 0, D3DDEVTYPE_HAL, D3DFMT_UNKNOWN, TRUE, D3DMULTISAMPLE_NONE, &q));
    P_HR("dsmatch_24s8", C(o, CheckDepthStencilMatch, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_D24S8)); P_HR("dsmatch_16", C(o, CheckDepthStencilMatch, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_D16)); P_HR("dsmatch_color", C(o, CheckDepthStencilMatch, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8));
    P_HR("conv_argb_x8", C(o, CheckDeviceFormatConversion, 0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8)); P_HR("conv_same", C(o, CheckDeviceFormatConversion, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8)); P_HR("conv_dxt1_dst", C(o, CheckDeviceFormatConversion, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_DXT1));
    memset(&c, 0, sizeof c); P_HR("caps", C(o, GetDeviceCaps, 0, D3DDEVTYPE_HAL, &c)); P_NUM("caps_devtype", c.DeviceType); P_NUM("caps_vs", c.VertexShaderVersion); P_NUM("caps_ps", c.PixelShaderVersion); P_NUM("caps_vs_const", c.MaxVertexShaderConst); P_NUM("caps_tex_4096", c.MaxTextureWidth >= 4096); P_NUM("caps_streams", c.MaxStreams); P_NUM("caps_blend_stages", c.MaxTextureBlendStages); P_NUM("caps_sim_tex", c.MaxSimultaneousTextures); P_NUM("caps_rts", c.NumSimultaneousRTs); P_NUM("caps_lights", c.MaxActiveLights); P_NUM("caps_clip_planes", c.MaxUserClipPlanes); P_NUM("caps_hwtnl", (c.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0); P_NUM("caps_tex_pow2", (c.TextureCaps & D3DPTEXTURECAPS_POW2) != 0); P_NUM("caps_square_only", (c.TextureCaps & D3DPTEXTURECAPS_SQUAREONLY) != 0); P_NUM("caps_group_master", c.NumberOfAdaptersInGroup); P_NUM("caps_can_autogen", (c.Caps2 & D3DCAPS2_CANAUTOGENMIPMAP) != 0); P_NUM("caps_separate_alpha", (c.PrimitiveMiscCaps & D3DPMISCCAPS_SEPARATEALPHABLEND) != 0); P_NUM("caps_scissor", (c.RasterCaps & D3DPRASTERCAPS_SCISSORTEST) != 0); P_NUM("caps_alpha_cmp", c.AlphaCmpCaps); P_NUM("caps_z_cmp", c.ZCmpCaps); P_NUM("caps_stencil", c.StencilCaps); P_NUM("caps_decl_types", c.DeclTypes); P_NUM("caps_line", c.LineCaps); P_NUM("caps_vertex_streams_offset", (c.DevCaps2 & D3DDEVCAPS2_STREAMOFFSET) != 0); P_NUM("caps_stretch_filters", c.StretchRectFilterCaps); P_NUM("caps_fvf", c.FVFCaps); P_NUM("caps_ps_instr", c.MaxPixelShader30InstructionSlots >= 512);
    C0(o, Release);
}

static void exports(void) {
    static const char *const n[] = { "Direct3DCreate9", "Direct3DCreate9Ex", "Direct3DCreate9On12", "Direct3DCreate9On12Ex", "Direct3DShaderValidatorCreate9", "D3DPERF_BeginEvent", "D3DPERF_EndEvent", "D3DPERF_GetStatus", "D3DPERF_QueryRepeatFrame", "D3DPERF_SetMarker", "D3DPERF_SetOptions", "D3DPERF_SetRegion", "DebugSetLevel", "DebugSetMute", "PSGPError", "PSGPSampleTexture", "Direct3D9EnableMaximizedWindowedModeShim" };
    static const char *const d[] = { "DirectDrawCreate", "DirectDrawCreateEx", "DirectDrawCreateClipper", "DirectDrawEnumerateA", "DirectDrawEnumerateW", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW", "DllGetClassObject", "DllCanUnloadNow", "GetDDSurfaceLocal", "AcquireDDThreadLock", "ReleaseDDThreadLock", "D3DParseUnknownCommand", "GetSurfaceFromDC" };
    HMODULE m = GetModuleHandleA("d3d9.dll"), dd = LoadLibraryA("ddraw.dll"); int k; for (k = 0; k < (int)(sizeof n / sizeof *n); k++) P_NUM(N("export_%s", n[k]), GetProcAddress(m, n[k]) != NULL);
    P_NUM("ddraw_loads", dd != NULL); if (dd) for (k = 0; k < (int)(sizeof d / sizeof *d); k++) P_NUM(N("ddraw_export_%s", d[k]), GetProcAddress(dd, d[k]) != NULL);
}

static void perf(void) {
    P_NUM("perf_status", D3DPERF_GetStatus()); P_NUM("perf_begin_0", D3DPERF_BeginEvent(0xffff0000, L"a")); P_NUM("perf_begin_1", D3DPERF_BeginEvent(0xff00ff00, L"b")); D3DPERF_SetMarker(0xff0000ff, L"m"); D3DPERF_SetRegion(0xff0000ff, L"r"); P_NUM("perf_end_1", D3DPERF_EndEvent()); P_NUM("perf_end_0", D3DPERF_EndEvent()); P_NUM("perf_end_extra", D3DPERF_EndEvent()); P_NUM("perf_repeat", D3DPERF_QueryRepeatFrame()); D3DPERF_SetOptions(1); P_NUM("perf_status_after_options", D3DPERF_GetStatus());
}

static void bad_create(void) { // đòi hỏi sai bị từ chối trước khi tới thiết bị
    IDirect3D9 *o; HWND w = d9_window(100, 80); D3DPRESENT_PARAMETERS p; IDirect3DDevice9 *d = NULL;
    if (!(o = Direct3DCreate9(32)) || !C0(o, GetAdapterCount)) { P_SKIP("bad_create"); if (o) C0(o, Release); return; }
    d9_pp(&p, w); if (C(o, CreateDevice, 0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &d) < 0) { P_SKIP("bad_create"); C0(o, Release); DestroyWindow(w); return; } C0(d, Release);
#define TRY(name, dt, fl) do { d = (IDirect3DDevice9 *)1; P_HR(name, C(o, CreateDevice, 0, dt, w, fl, &p, &d)); P_NUM(N("%s_out_null", name), d == NULL); if (d && d != (IDirect3DDevice9 *)1) C0(d, Release); } while (0)
    d9_pp(&p, w); TRY("dev_no_vp_flag", D3DDEVTYPE_HAL, 0); TRY("dev_hw_and_sw", D3DDEVTYPE_HAL, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_SOFTWARE_VERTEXPROCESSING); TRY("dev_pure_sw", D3DDEVTYPE_HAL, D3DCREATE_PUREDEVICE | D3DCREATE_SOFTWARE_VERTEXPROCESSING); TRY("dev_sw_type", D3DDEVTYPE_SW, D3DCREATE_SOFTWARE_VERTEXPROCESSING);
    d9_pp(&p, w); p.SwapEffect = (D3DSWAPEFFECT)0; TRY("dev_swap0", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.SwapEffect = D3DSWAPEFFECT_COPY; p.BackBufferCount = 2; TRY("dev_copy_2_buffers", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.SwapEffect = D3DSWAPEFFECT_FLIPEX; TRY("dev_flipex_plain", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.SwapEffect = D3DSWAPEFFECT_OVERLAY; TRY("dev_overlay", D3DDEVTYPE_HAL, 0x40);
    d9_pp(&p, w); p.BackBufferCount = 4; TRY("dev_4_buffers", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.BackBufferFormat = D3DFMT_DXT1; TRY("dev_bb_dxt1", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_UNKNOWN; TRY("dev_autods_unknown", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_A8R8G8B8; TRY("dev_autods_color", D3DDEVTYPE_HAL, 0x40);
    d9_pp(&p, w); p.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES; p.SwapEffect = D3DSWAPEFFECT_COPY; TRY("dev_msaa_copy", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES; p.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER; TRY("dev_msaa_lockable", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.PresentationInterval = 0x40; TRY("dev_interval_bad", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.PresentationInterval = D3DPRESENT_INTERVAL_TWO; TRY("dev_interval_two_windowed", D3DDEVTYPE_HAL, 0x40); d9_pp(&p, w); p.FullScreen_RefreshRateInHz = 60; TRY("dev_hz_windowed", D3DDEVTYPE_HAL, 0x40);
    d9_pp(&p, w); p.hDeviceWindow = NULL; d = (IDirect3DDevice9 *)1; P_HR("dev_no_window", C(o, CreateDevice, 0, D3DDEVTYPE_HAL, NULL, 0x40, &p, &d)); if (d && d != (IDirect3DDevice9 *)1) C0(d, Release);
    d9_pp(&p, w); p.Windowed = FALSE; p.BackBufferWidth = 123; p.BackBufferHeight = 77; d = (IDirect3DDevice9 *)1; P_HR("dev_full_odd_size", C(o, CreateDevice, 0, D3DDEVTYPE_HAL, w, 0x40, &p, &d)); if (d && d != (IDirect3DDevice9 *)1) C0(d, Release);
    d9_pp(&p, w); P_HR("dev_bad_adapter", C(o, CreateDevice, 77, D3DDEVTYPE_HAL, w, 0x40, &p, &d)); P_HR("dev_null_pp", C(o, CreateDevice, 0, D3DDEVTYPE_HAL, w, 0x40, NULL, &d));
    C0(o, Release); DestroyWindow(w);
}

PROBE_MAIN({ "create", create }, { "create_ex", create_ex }, { "adapters", adapters }, { "checks", checks }, { "exports", exports }, { "perf", perf }, { "bad_create", bad_create })
