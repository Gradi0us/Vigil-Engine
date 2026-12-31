// Phần dùng chung của các bộ dò glvk__*.c dùng OpenGL 1.1 qua WGL: cửa sổ 64x64, ngữ cảnh, đọc điểm ảnh.
#pragma once
#include "probe.h"
#include <GL/gl.h>
#include <math.h>
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#define N(...) (sprintf(g_nm, __VA_ARGS__), g_nm)
#define GW 64
static char g_nm[256];
static HWND g_wnd; static HDC g_dc; static HGLRC g_rc;

static HWND gl_window(int w, int h) { static int reg; HWND o; if (!reg) { WNDCLASSA c; memset(&c, 0, sizeof c); c.style = CS_OWNDC; c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(NULL); c.lpszClassName = "VigilProbeGL"; RegisterClassA(&c); reg = 1; } o = CreateWindowA("VigilProbeGL", "gl", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 40, 40, w, h, NULL, NULL, GetModuleHandleA(NULL), NULL); if (o) ShowWindow(o, SW_SHOWNOACTIVATE); return o; }
static void gl_pfd(PIXELFORMATDESCRIPTOR *p) { memset(p, 0, sizeof *p); p->nSize = sizeof *p; p->nVersion = 1; p->dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; p->iPixelType = PFD_TYPE_RGBA; p->cColorBits = 32; p->cAlphaBits = 8; p->cDepthBits = 24; p->cStencilBits = 8; p->cAccumBits = 64; p->iLayerType = PFD_MAIN_PLANE; }
static void gl_2d(void) { glViewport(0, 0, GW, GW); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, GW, 0, GW, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity(); }
static int gl_begin(const char *sec) {
    PIXELFORMATDESCRIPTOR p; int f; g_rc = NULL; g_wnd = gl_window(GW, GW); g_dc = GetDC(g_wnd); gl_pfd(&p); f = ChoosePixelFormat(g_dc, &p); if (f && SetPixelFormat(g_dc, f, &p)) g_rc = wglCreateContext(g_dc);
    if (!g_rc || !wglMakeCurrent(g_dc, g_rc)) { P_SKIP(sec); if (g_rc) wglDeleteContext(g_rc); ReleaseDC(g_wnd, g_dc); DestroyWindow(g_wnd); return 0; }
    gl_2d(); glDisable(GL_DITHER); glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glClearColor(0, 0, 0, 0); return 1;
}
static void gl_end(void) { wglMakeCurrent(NULL, NULL); wglDeleteContext(g_rc); ReleaseDC(g_wnd, g_dc); DestroyWindow(g_wnd); }
static DWORD rgb(int x, int y) { BYTE b[4] = { 0 }; glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(x, y, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, b); return (DWORD)b[0] << 16 | b[1] << 8 | b[2]; }
// lệch vài đơn vị vì cách làm tròn thì in giá trị lý thuyết
static void P_RGB(const char *n, DWORD got, DWORD ideal, int tol) { int k, ok = 1; for (k = 0; k < 24; k += 8) { int d = (int)(got >> k & 255) - (int)(ideal >> k & 255); if (d > tol || d < -tol) ok = 0; } printf("%s = %06lx\n", n, (unsigned long)(ok ? ideal : got)); }
static void px(const char *n, int x, int y, DWORD ideal) { P_RGB(n, rgb(x, y), ideal, 3); }
static void P_ERR(const char *n) { printf("%s_err = %x\n", n, glGetError()); while (glGetError()) { static int k; if (++k > 100) break; } }
static void col(DWORD c) { glColor3ub((GLubyte)(c >> 16), (GLubyte)(c >> 8), (GLubyte)c); }
static void rect(int a, int b, int c, int d) { glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2i(a, b); glTexCoord2f(1, 0); glVertex2i(c, b); glTexCoord2f(1, 1); glVertex2i(c, d); glTexCoord2f(0, 1); glVertex2i(a, d); glEnd(); }
static void clr(void) { glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT); }
static int geti(GLenum e) { GLint v[16] = { 0 }; glGetIntegerv(e, v); return v[0]; }
