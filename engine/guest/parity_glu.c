// Cùng tệp PE chạy trên Windows và Vigil. Chỉ dùng cửa sổ ẩn để đọc ma trận.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>

int _fltused;
static unsigned checks, errors;

static void write_text(const char *s) {
    DWORD len = 0, written;
    while (s[len]) ++len;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, len, &written, NULL);
}
static void number(unsigned n) {
    char buf[11], *p = &buf[10];
    *p = 0;
    do { *--p = (char)('0' + n % 10); n /= 10; } while (n);
    write_text(p);
}
static void check(int ok, const char *name) {
    ++checks;
    if (ok) return;
    ++errors;
    write_text("ERR glu "); write_text(name); write_text("\r\n");
}
static int near_value(double got, double expected, double epsilon) {
    return got >= expected - epsilon && got <= expected + epsilon;
}

typedef int (APIENTRY *Project)(double, double, double, const double *, const double *,
                                const GLint *, double *, double *, double *);
typedef const GLubyte *(APIENTRY *GetString)(GLenum);
typedef void (APIENTRY *LookAt)(double, double, double, double, double, double, double, double, double);
typedef void (APIENTRY *PickMatrix)(double, double, double, double, GLint *);
static const double identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
static const GLint viewport[4] = {-13, 7, 800, 480};

static void strings(GetString get) {
    const GLubyte *v = get(GLU_VERSION), *e = get(GLU_EXTENSIONS);
    // Chỉ đối chiếu phần số. Tên nhà cung cấp tuỳ thư viện.
    check(v && v[0]=='1' && v[1]=='.' && v[2]=='2' && v[3]=='.' &&
          v[4]=='2' && v[5]=='.' && v[6]=='0' && v[7]==' ', "version");
    check(v && get(GLU_VERSION) == v, "version lifetime");
    check(e && !*e, "extensions");
    check(!get(0xffffffffu), "invalid string");
}
static void coordinates(Project project, Project unproject) {
    static const double model[16] = {0,1,0,0, -1,0,0,0, 0,0,2,0, 2,-2,-6,1};
    static const double proj[16] = {2,0,0,0, 0,3,0,0, 0,0,-1.5,-1, 0,0,-2.5,0};
    static const double offset[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, -67108864.25,0,0,1};
    static const double swap_zw[16] = {1,0,0,0, 0,1,0,0, 0,0,0,1, 0,0,1,0};
    static const double skew[16] = {1,0,0,1, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    static const double singular[16] = {1,0,0,0, 0,1,0,0, 1,1,0,0, 0,0,0,1};
    double x = 0, y = 0, z = 0;
    check(project(0,0,0, identity,identity,viewport, &x,&y,&z) == 1 &&
          x == 387 && y == 247 && z == 0.5, "viewport origin");
    check(project(2,-3,4, identity,identity,viewport, &x,&y,&z) == 1 &&
          x == 1187 && y == -473 && z == 2.5, "outside clip volume");
    // (2.5,1,1) -> (1,0.5,-4,1) -> (2,1.5,3.5,4) trước phép chia phối cảnh.
    check(project(2.5,1,1, model,proj,viewport, &x,&y,&z) == 1 &&
          x == 587 && y == 337 && z == 0.9375, "perspective");
    check(unproject(587,337,0.9375, model,proj,viewport, &x,&y,&z) == 1 &&
          near_value(x,2.5,1e-11) && near_value(y,1,1e-11) && near_value(z,1,1e-11),
          "inverse with pivot");
    check(project(67108864.75,0,0, offset,identity,viewport, &x,&y,&z) == 1 &&
          x == 587 && y == 247 && z == 0.5, "double precision");
    check(unproject(587,247,0.5, offset,identity,viewport, &x,&y,&z) == 1 &&
          x == 67108864.75 && y == 0 && z == 0, "inverse double precision");
    check(project(-3,1,2, identity,skew,viewport, &x,&y,&z) == 1 &&
          x == 987 && y == 127 && z == 0, "negative w");
    check(unproject(987,127,0, identity,skew,viewport, &x,&y,&z) == 1 &&
          x == -3 && y == 1 && z == 2, "inverse negative w");
    x = 11; y = 22; z = 33;
    check(project(3,4,0, identity,swap_zw,viewport, &x,&y,&z) == 0 &&
          x == 11 && y == 22 && z == 33, "project w=0");
    check(unproject(3,4,0.5, identity,swap_zw,viewport, &x,&y,&z) == 0 &&
          x == 11 && y == 22 && z == 33, "unproject w=0");
    check(unproject(3,4,0.25, singular,identity,viewport, &x,&y,&z) == 0 &&
          x == 11 && y == 22 && z == 33, "singular model");
}

static void matrix(GLenum mode, const double *expected, const char *name) {
    GLdouble m[16];
    int i;
    glGetDoublev(mode, m);
    for (i = 0; i < 16 && near_value(m[i], expected[i], 1e-5); ++i) {}
    check(i == 16, name);
    if (i < 16) { write_text("  index="); number(i); write_text("\r\n"); }
}
static void stack(LookAt look, PickMatrix pick) {
    static const double view[16] = {1.6,0,2.4,0, 0,3,0,0, -1.2,0,3.2,0, -2.8,-6,-19.2,1};
    static const double selected[16] = {16,0,0,0, 0,12,0,0, 0,0,4,0, 2,-3,0,1};
    static const double initial[16] = {2,0,0,0, 0,3,0,0, 0,0,4,0, 0,0,0,1};
    static const double coincident[16] = {0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1};
    GLint vp[4] = {10,20,640,480};
    GLuint list = glGenLists(1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glPushMatrix();
    look(4,2,3, 4,2,3, 0,1,0);
    matrix(GL_MODELVIEW_MATRIX, coincident, "coincident eye and center");
    glLoadIdentity();
    glScaled(2,3,4);
    look(4,2,3, 1,2,-1, 3,5,4);
    matrix(GL_MODELVIEW_MATRIX, view, "look at");
    glPopMatrix();
    matrix(GL_MODELVIEW_MATRIX, identity, "restore modelview");
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glScaled(2,3,4);
    glPushMatrix();
    pick(290,320,-80,120,vp);
    matrix(GL_PROJECTION_MATRIX, initial, "negative pick width");
    pick(290,320,80,0,vp);
    matrix(GL_PROJECTION_MATRIX, initial, "zero pick height");
    pick(290,320,80,120,vp);
    matrix(GL_PROJECTION_MATRIX, selected, "pick");
    glPopMatrix();
    matrix(GL_PROJECTION_MATRIX, initial, "restore projection");
    check(list != 0, "glGenLists");
    if (list) {
        glNewList(list, GL_COMPILE);
        pick(290,320,80,120,vp);
        glEndList();
        vp[2] = 320;
        matrix(GL_PROJECTION_MATRIX, initial, "deferred pick");
        glCallList(list);
        matrix(GL_PROJECTION_MATRIX, selected, "captured viewport");
        glDeleteLists(list, 1);
    }
    matrix(GL_MODELVIEW_MATRIX, identity, "separate stacks");
    check(glGetError() == GL_NO_ERROR, "GL error");
}
static void hidden_context(LookAt look, PickMatrix pick) {
    static WNDCLASSA wc;
    static PIXELFORMATDESCRIPTOR pf;
    HWND w;
    HDC dc;
    HGLRC rc = NULL;
    int format, current;
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "ParityGlu";
    if (!RegisterClassA(&wc)) { check(0, "window class"); return; }
    w = CreateWindowA(wc.lpszClassName, "GLU", WS_POPUP, 0,0,64,64,NULL,NULL,wc.hInstance,NULL);
    if (!w) { check(0, "hidden window"); return; }
    dc = GetDC(w);
    pf.nSize = sizeof pf; pf.nVersion = 1;
    pf.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pf.iPixelType = PFD_TYPE_RGBA; pf.cColorBits = 32; pf.cDepthBits = 24;
    format = dc ? ChoosePixelFormat(dc, &pf) : 0;
    if (format && SetPixelFormat(dc, format, &pf)) rc = wglCreateContext(dc);
    current = rc && wglMakeCurrent(dc, rc);
    check(current, "hidden WGL context");
    if (current) {
        stack(look, pick);
        wglMakeCurrent(NULL, NULL);
    }
    if (rc) wglDeleteContext(rc);
    if (dc) ReleaseDC(w, dc);
    DestroyWindow(w);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
}
void __cdecl start(void) {
    HMODULE dll = LoadLibraryA("glu32.dll");
    check(dll != NULL, "LoadLibrary");
    if (dll) {
        GetString get = (GetString)(void *)GetProcAddress(dll,"gluGetString");
        Project project = (Project)(void *)GetProcAddress(dll,"gluProject");
        Project unproject = (Project)(void *)GetProcAddress(dll,"gluUnProject");
        LookAt look = (LookAt)(void *)GetProcAddress(dll,"gluLookAt");
        PickMatrix pick = (PickMatrix)(void *)GetProcAddress(dll,"gluPickMatrix");
        check(get != NULL, "gluGetString");
        check(project != NULL, "gluProject");
        check(unproject != NULL, "gluUnProject");
        check(look != NULL, "gluLookAt");
        check(pick != NULL, "gluPickMatrix");
        if (get) strings(get);
        if (project && unproject) coordinates(project, unproject);
        write_text("QA GLU math checks="); number(checks); write_text(" errors="); number(errors); write_text("\r\n");
        if (look && pick) hidden_context(look,pick);
        FreeLibrary(dll);
    }
    write_text("QA GLU checks="); number(checks); write_text(" errors="); number(errors); write_text("\r\n");
    ExitProcess(errors != 0);
}
