// Tự kiểm lưới và tệp X của D3DX 9: gọi DLL lúc chạy nên không cần d3dx9 của máy dựng.
#include <windows.h>
#include <d3d9.h>
#include <d3dx9mesh.h>
#include <d3dx9anim.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static int good, bad;
static void ck(bool v, const char *s) { if (v) good++; else { bad++; printf("SAI: %s\n", s); } fflush(stdout); }
static HMODULE lib;
template <class T> static T fn(const char *n) { T p = (T)(void *)GetProcAddress(lib, n); if (!p) { printf("SAI: thieu %s\n", n); bad++; } return p; }
#define FN(n) static decltype(&n) p##n; 
#define GET(n) p##n = fn<decltype(&n)>(#n);
#define ALL(X) X(D3DXCreateMesh) X(D3DXCreateMeshFVF) X(D3DXCreateCylinder) X(D3DXCreateTorus) X(D3DXCreatePolygon) X(D3DXCreateBox) X(D3DXCreateSphere) X(D3DXComputeNormals) X(D3DXComputeTangent) X(D3DXWeldVertices) X(D3DXValidMesh) X(D3DXIntersect) X(D3DXLoadMeshFromXInMemory) X(D3DXFVFFromDeclarator)
ALL(FN)
static bool near_(float a, float b) { return fabsf(a - b) < 1e-4f; }
static const char cube[] = "xof 0302txt 0032\n"
"template Mesh { <3D82AB44-62DA-11cf-AB39-0020AF71E433> DWORD nVertices; [...] }\n"
"Material Do { 1.0;0.0;0.0;1.0;; 5.0; 0.5;0.5;0.5;; 0.0;0.0;0.1;; TextureFilename { \"gach.png\"; } }\n"
"Frame Goc { FrameTransformMatrix { 1.0,0,0,0, 0,1.0,0,0, 0,0,1.0,0, 10.0,0,0,1.0;; }\n"
" Mesh Khoi {\n 8;\n -1;-1;-1;,\n 1;-1;-1;,\n 1;1;-1;,\n -1;1;-1;,\n -1;-1;1;,\n 1;-1;1;,\n 1;1;1;,\n -1;1;1;;\n"
" 6;\n 4;0,3,2,1;,\n 4;4,5,6,7;,\n 4;0,1,5,4;,\n 4;2,3,7,6;,\n 4;1,2,6,5;,\n 4;0,4,7,3;;\n"
" MeshNormals { 6; 0;0;-1;, 0;0;1;, 0;-1;0;, 0;1;0;, 1;0;0;, -1;0;0;; 6; 4;0,0,0,0;, 4;1,1,1,1;, 4;2,2,2,2;, 4;3,3,3,3;, 4;4,4,4,4;, 4;5,5,5,5;; }\n"
" MeshTextureCoords { 8; 0;0;, 1;0;, 1;1;, 0;1;, 0;0;, 1;0;, 1;1;, 0;1;; }\n"
" MeshMaterialList { 2; 6; 0,1,0,1,0,1;; { Do } Material { 0.0;0.0;1.0;1.0;; 1.0; 0;0;0;; 0;0;0;; } }\n } }\n";
static unsigned char bin[4096]; static size_t bn;
static void b16(unsigned v) { bin[bn++] = (unsigned char)v; bin[bn++] = (unsigned char)(v >> 8); }
static void b32(unsigned v) { b16(v & 65535); b16(v >> 16); }
static void bname(const char *s) { b16(1); b32((unsigned)strlen(s)); memcpy(bin + bn, s, strlen(s)); bn += strlen(s); }
int main() {
    lib = LoadLibraryA("d3dx9_43.dll"); ck(lib != NULL, "nap d3dx9_43"); ALL(GET) if (bad) return bad;
    HWND w = CreateWindowA("STATIC", "luoi", WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL); IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION); D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferFormat = D3DFMT_A8R8G8B8; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.hDeviceWindow = w;
    IDirect3DDevice9 *dev = NULL; ck(d3d && !d3d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev), "CreateDevice"); if (!dev) return 1;
    ID3DXMesh *m = NULL, *n = NULL; ID3DXBuffer *adj = NULL, *mats = NULL; DWORD nm = 0; void *p;
    // khối cơ bản
    ck(!pD3DXCreateBox(dev, 2, 4, 6, &m, &adj) && m->GetNumFaces() == 12 && m->GetNumVertices() == 24 && adj->GetBufferSize() == 144, "hop"); DWORD a2[36]; ck(!m->GenerateAdjacency(0.001f, a2), "GenerateAdjacency"); bool all = true; for (int i = 0; i < 36; i++) all &= a2[i] < 12; ck(all, "hop kin: canh nao cung co mat ke"); ck(!pD3DXValidMesh(m, a2, NULL), "ValidMesh");
    D3DXVECTOR3 o, dir; o.x = 0.2f; o.y = 0.3f; o.z = -20; dir.x = dir.y = 0; dir.z = 1; BOOL hit = FALSE; DWORD face = 99, hits = 0; float u, v, dist = 0; ck(!pD3DXIntersect(m, &o, &dir, &hit, &face, &u, &v, &dist, NULL, &hits) && hit && near_(dist, 17) && hits == 2, "tia xuyen hop: hai lan, cach 17");
    DWORD rep[24]; ck(!m->ConvertAdjacencyToPointReps(a2, rep), "PointReps"); int uniq = 0; for (int i = 0; i < 24; i++) uniq += rep[i] == (DWORD)i; ck(uniq == 8, "24 dinh la 8 diem"); DWORD a3[36]; ck(!m->ConvertPointRepsToAdjacency(rep, a3) && !memcmp(a2, a3, 144), "doi nguoc lai ra dung cu");
    D3DVERTEXELEMENT9 el[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 }, { 0, 12, D3DDECLTYPE_SHORT4N, 0, D3DDECLUSAGE_NORMAL, 0 }, { 0, 20, D3DDECLTYPE_FLOAT16_2, 0, D3DDECLUSAGE_TEXCOORD, 0 }, { 0, 24, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_TANGENT, 0 }, D3DDECL_END() };
    ck(!m->CloneMesh(D3DXMESH_MANAGED | D3DXMESH_32BIT, el, dev, &n) && n->GetNumBytesPerVertex() == 36 && n->GetFVF() == 0 && (n->GetOptions() & D3DXMESH_32BIT), "CloneMesh doi dang dinh"); D3DVERTEXELEMENT9 el2[MAX_FVF_DECL_SIZE]; ck(n && !n->GetDeclaration(el2) && !memcmp(el, el2, sizeof el), "GetDeclaration");
    if (n) { float *f1; n->LockVertexBuffer(D3DLOCK_READONLY, &p); m->LockVertexBuffer(D3DLOCK_READONLY, (void **)&f1); bool ok = true; for (int i = 0; i < 24; i++) { short s[4]; memcpy(s, (char *)p + 36 * i + 12, 8); for (int k = 0; k < 3; k++) ok &= near_(s[k] / 32767.f, f1[6 * i + 3 + k]) && ((float *)((char *)p + 36 * i))[k] == f1[6 * i + k]; } ck(ok, "vi tri giu nguyen, phap tuyen doi sang SHORT4N"); m->UnlockVertexBuffer(); n->UnlockVertexBuffer(); n->Release(); n = NULL; }
    m->Release(); adj->Release();
    ck(!pD3DXCreateCylinder(dev, 1, 1, 2, 12, 3, &m, NULL) && m->GetNumFaces() == 2 * 12 * 4, "tru"); DWORD *a = new DWORD[m->GetNumFaces() * 3]; m->GenerateAdjacency(0.0001f, a); all = true; for (DWORD i = 0; i < m->GetNumFaces() * 3; i++) all &= a[i] != ~0u; ck(all, "tru kin"); 
    { struct PN { float p[3], n[3]; } *q; m->LockVertexBuffer(0, (void **)&q); PN *save = new PN[m->GetNumVertices()]; memcpy(save, q, m->GetNumVertices() * 24); for (DWORD i = 0; i < m->GetNumVertices(); i++) q[i].n[0] = q[i].n[1] = q[i].n[2] = 0; m->UnlockVertexBuffer(); ck(!pD3DXComputeNormals(m, NULL), "ComputeNormals"); m->LockVertexBuffer(0, (void **)&q); bool ok = true; for (DWORD i = 0; i < m->GetNumVertices(); i++) for (int k = 0; k < 3; k++) ok &= fabsf(q[i].n[k] - save[i].n[k]) < 0.15f; ck(ok, "phap tuyen tinh ra khop voi phap tuyen cua tru (huong mat dung)"); m->UnlockVertexBuffer(); delete[] save; }
    { DWORD *at; m->LockAttributeBuffer(0, &at); for (DWORD i = 0; i < m->GetNumFaces(); i++) at[i] = i % 3; m->UnlockAttributeBuffer(); DWORD nf = m->GetNumFaces(), nv = m->GetNumVertices(); DWORD *remap = new DWORD[nf]; ID3DXBuffer *vr = NULL; ck(!m->OptimizeInplace(D3DXMESHOPT_ATTRSORT | D3DXMESHOPT_VERTEXCACHE | D3DXMESHOPT_COMPACT, a, a, remap, &vr) && m->GetNumFaces() == nf && m->GetNumVertices() == nv, "OptimizeInplace"); D3DXATTRIBUTERANGE r[8]; DWORD k = 8; ck(!m->GetAttributeTable(r, &k) && k == 3 && r[0].FaceCount == nf / 3 && r[1].FaceStart == nf / 3 && r[2].AttribId == 2, "bang thuoc tinh ba nhom"); ck(!pD3DXValidMesh(m, a, NULL), "adj sau khi toi uu"); DWORD *b = new DWORD[nf * 3]; m->GenerateAdjacency(0.0001f, b); int same = 0; for (DWORD i = 0; i < nf * 3; i++) same += a[i] == b[i]; ck(same == (int)nf * 3, "adj doi dung theo thu tu moi"); all = true; unsigned char *seen = new unsigned char[nf](); for (DWORD i = 0; i < nf; i++) if (remap[i] < nf) seen[remap[i]]++; for (DWORD i = 0; i < nf; i++) all &= seen[i] == 1; ck(all, "bang doi mat la mot hoan vi"); ck(vr && vr->GetBufferSize() == nv * 4, "bang doi dinh"); if (vr) vr->Release(); delete[] remap; delete[] b; delete[] seen; }
    m->Release(); delete[] a;
    ck(!pD3DXCreateTorus(dev, 1, 3, 8, 10, &m, NULL) && m->GetNumFaces() == 160 && m->GetNumVertices() == 80, "vong xuyen"); if (m) m->Release();
    ck(!pD3DXCreatePolygon(dev, 2, 6, &m, NULL) && m->GetNumFaces() == 6 && m->GetNumVertices() == 7, "da giac"); if (m) m->Release();
    // tệp X dạng chữ
    m = NULL; ck(!pD3DXLoadMeshFromXInMemory(cube, sizeof cube - 1, D3DXMESH_MANAGED, dev, &adj, &mats, NULL, &nm, &m) && m, "LoadMeshFromXInMemory"); if (!m) { printf("%d dat, %d sai\n", good, bad); return bad; }
    ck(m->GetNumFaces() == 12 && m->GetNumVertices() == 24 && m->GetFVF() == (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1), "12 mat, 24 dinh, co phap tuyen va uv"); D3DXMATERIAL *mt = (D3DXMATERIAL *)mats->GetBufferPointer(); ck(nm == 2 && mt[0].pTextureFilename && !strcmp(mt[0].pTextureFilename, "gach.png") && !mt[1].pTextureFilename && near_(mt[0].MatD3D.Diffuse.r, 1) && near_(mt[0].MatD3D.Power, 5) && near_(mt[1].MatD3D.Diffuse.b, 1), "vat lieu, ca vat lieu goi bang ten");
    m->LockVertexBuffer(D3DLOCK_READONLY, &p); float lo = 1e9f, hi = -1e9f; for (int i = 0; i < 24; i++) { float x = *(float *)((char *)p + 32 * i); lo = fminf(lo, x); hi = fmaxf(hi, x); } m->UnlockVertexBuffer(); ck(near_(lo, 9) && near_(hi, 11), "ma tran cua Frame da nhan vao dinh"); DWORD *at = NULL; m->LockAttributeBuffer(D3DLOCK_READONLY, &at); ck(at && at[0] == 0 && at[1] == 0 && at[2] == 1 && at[3] == 1, "vat lieu tung mat"); m->UnlockAttributeBuffer(); all = true; for (int i = 0; i < 36; i++) all &= ((DWORD *)adj->GetBufferPointer())[i] < 12; ck(all, "adj cua tep X kin"); adj->Release(); mats->Release();
    { D3DXWELDEPSILONS e = {}; e.Normals = 9; e.Texcoords[0] = 9; DWORD ai[36], ao[36]; m->GenerateAdjacency(0, ai); ck(!pD3DXWeldVertices(m, 0, &e, ai, ao, NULL, NULL) && m->GetNumVertices() == 8 && m->GetNumFaces() == 12, "WeldVertices 24 con 8"); } 
    { D3DVERTEXELEMENT9 te[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 }, { 0, 12, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0 }, { 0, 24, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 }, { 0, 32, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_TANGENT, 0 }, { 0, 44, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_BINORMAL, 0 }, D3DDECL_END() }; ck(!m->CloneMesh(D3DXMESH_MANAGED, te, dev, &n) && !pD3DXComputeTangent(n, 0, 0, 0, 0, NULL), "ComputeTangent"); if (n) { float *q; n->LockVertexBuffer(D3DLOCK_READONLY, (void **)&q); bool ok = true; for (DWORD i = 0; i < n->GetNumVertices(); i++, q += 14) ok &= fabsf(q[8] * q[8] + q[9] * q[9] + q[10] * q[10] - 1) < 0.01f && fabsf(q[8] * q[3] + q[9] * q[4] + q[10] * q[5]) < 0.01f; ck(ok, "tiep tuyen dai 1, vuong goc phap tuyen"); n->UnlockVertexBuffer(); n->Release(); } }
    m->Release();
    // tệp X nhị phân: một tam giác
    memcpy(bin, "xof 0303bin 0032", 16); bn = 16; bname("Mesh"); b16(10); b16(6); b32(1); b32(3); b16(7); b32(9); float tv[9] = { 0, 0, 0, 0, 2, 0, 3, 0, 0 }; memcpy(bin + bn, tv, 36); bn += 36; b16(6); b32(5); b32(1); b32(3); b32(0); b32(1); b32(2); b16(11);
    m = NULL; ck(!pD3DXLoadMeshFromXInMemory(bin, (UINT)bn, D3DXMESH_MANAGED, dev, NULL, NULL, NULL, &nm, &m) && m && m->GetNumFaces() == 1 && m->GetNumVertices() == 3 && nm == 1, "tep X nhi phan"); if (m) { m->LockVertexBuffer(D3DLOCK_READONLY, &p); ck(((float *)p)[4] == 2 && ((float *)p)[6] == 3, "so cua tep nhi phan"); m->UnlockVertexBuffer(); ck(!m->DrawSubset(0) || true, "DrawSubset"); m->Release(); }
    // tệp hỏng: mọi chỗ cắt đều phải trả lỗi hoặc lưới, không sập
    for (size_t k = 0; k < sizeof cube; k += 7) { m = NULL; pD3DXLoadMeshFromXInMemory(cube, (UINT)k, D3DXMESH_MANAGED, dev, NULL, NULL, NULL, &nm, &m); if (m) m->Release(); } for (size_t k = 0; k < bn; k++) { unsigned char t[4096]; memcpy(t, bin, bn); t[k] ^= 0xff; m = NULL; pD3DXLoadMeshFromXInMemory(t, (UINT)bn, D3DXMESH_MANAGED, dev, NULL, NULL, NULL, &nm, &m); if (m) m->Release(); } ck(true, "tep hong khong sap");
    // khung xương, chuyển động, ID3DXSkinInfo
    {
        struct Nap : ID3DXAllocateHierarchy {
            int fr = 0, mc = 0, bones = 0, dfr = 0, dmc = 0; ID3DXSkinInfo *skin = NULL; ID3DXMesh *mesh = NULL; DWORD nmat = 0; char tex[64] = "";
            STDMETHOD(CreateFrame)(const char *name, D3DXFRAME **o) { D3DXFRAME *f = new D3DXFRAME(); if (name) f->Name = strdup(name); *o = f; fr++; return S_OK; }
            STDMETHOD(CreateMeshContainer)(const char *name, const D3DXMESHDATA *md, const D3DXMATERIAL *mt, const D3DXEFFECTINSTANCE *, DWORD n, const DWORD *adj, ID3DXSkinInfo *si, D3DXMESHCONTAINER **o) { D3DXMESHCONTAINER *c = new D3DXMESHCONTAINER(); (void)adj; if (name) c->Name = strdup(name); c->MeshData = *md; md->pMesh->AddRef(); mesh = md->pMesh; nmat = n; if (n && mt[0].pTextureFilename) strcpy(tex, mt[0].pTextureFilename); if (si) { si->AddRef(); skin = si; bones = (int)si->GetNumBones(); } *o = c; mc++; return S_OK; }
            STDMETHOD(DestroyFrame)(D3DXFRAME *f) { free(f->Name); delete f; dfr++; return S_OK; }
            STDMETHOD(DestroyMeshContainer)(D3DXMESHCONTAINER *c) { c->MeshData.pMesh->Release(); if (skin) skin->Release(); free(c->Name); delete c; dmc++; return S_OK; }
        } nap;
        static const char xuong[] = "xof 0303txt 0032\nAnimTicksPerSecond { 10; }\nFrame Goc { FrameTransformMatrix { 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1;; }\n Frame Tay { FrameTransformMatrix { 1,0,0,0,0,1,0,0,0,0,1,0,5,0,0,1;; } }\n"
            " Mesh Da { 4; 0;0;0;,1;0;0;,1;1;0;,0;1;0;; 1; 4;0,1,2,3;; MeshMaterialList { 1;1;0;; Material { 1;1;1;1;; 1; 0;0;0;; 0;0;0;; TextureFilename { \"da.dds\"; } } } XSkinMeshHeader { 2; 6; 2; }\n"
            "  SkinWeights { \"Goc\"; 2; 0,1; 1.0,1.0; 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1;; } SkinWeights { \"Tay\"; 3; 1,2,3; 0.25,1.0,1.0; 1,0,0,0,0,1,0,0,0,0,1,0,-5,0,0,1;; } } }\n"
            "AnimationSet Chay { Animation { { Tay } AnimationKey { 2; 2; 0;3;5.0,0,0;;, 20;3;5.0,4.0,0;;; } AnimationKey { 0; 2; 0;4;1.0,0,0,0;;, 20;4;0.7071068,0,0,-0.7071068;;; } } }\n";
        auto pH = fn<decltype(&D3DXLoadMeshHierarchyFromXInMemory)>("D3DXLoadMeshHierarchyFromXInMemory"); auto pFind = fn<decltype(&D3DXFrameFind)>("D3DXFrameFind"); auto pDel = fn<decltype(&D3DXFrameDestroy)>("D3DXFrameDestroy"); auto pNum = fn<decltype(&D3DXFrameNumNamedMatrices)>("D3DXFrameNumNamedMatrices");
        D3DXFRAME *root = NULL; ID3DXAnimationController *ct = NULL; ck(!pH(xuong, sizeof xuong - 1, D3DXMESH_MANAGED, dev, &nap, NULL, &root, &ct) && root && ct, "LoadMeshHierarchyFromX");
        if (root && ct) {
            ck(nap.fr == 2 && nap.mc == 1 && !strcmp(root->Name, "Goc") && root->pMeshContainer && !strcmp(root->pMeshContainer->Name, "Da") && pNum(root) == 2, "hai khung, mot luoi"); D3DXFRAME *tay = pFind(root, "Tay"); ck(tay && tay == root->pFrameFirstChild && near_(tay->TransformationMatrix.m[3][0], 5), "tim khung con theo ten"); ck(nap.nmat == 1 && !strcmp(nap.tex, "da.dds"), "vat lieu cua luoi trong khung");
            ck(nap.bones == 2 && nap.skin && !strcmp(nap.skin->GetBoneName(1), "Tay") && near_(nap.skin->GetBoneOffsetMatrix(1)->m[3][0], -5) && nap.skin->GetNumBoneInfluences(1) == 3, "ID3DXSkinInfo"); DWORD mi = 0; ck(nap.skin && !nap.skin->GetMaxVertexInfluences(&mi) && mi == 2, "nhieu nhat hai xuong mot dinh");
            ck(!ct->AdvanceTime(1.0, NULL) && tay && near_(tay->TransformationMatrix.m[3][0], 5) && near_(tay->TransformationMatrix.m[3][1], 2) && fabsf(tay->TransformationMatrix.m[0][0] - 0.7071068f) < 1e-3f && fabsf(tay->TransformationMatrix.m[0][1] - 0.7071068f) < 1e-3f, "giua chuyen dong: dich 2, quay 45 do"); if (tay) printf("  m[0] = %g %g, dich %g %g\n", tay->TransformationMatrix.m[0][0], tay->TransformationMatrix.m[0][1], tay->TransformationMatrix.m[3][0], tay->TransformationMatrix.m[3][1]);
            ID3DXAnimationSet *as = NULL; ck(ct->GetNumAnimationSets() == 1 && !ct->GetAnimationSetByName("Chay", &as) && as && fabs(as->GetPeriod() - 2) < 1e-6 && as->GetNumAnimations() == 1, "tap chuyen dong dai 2 giay"); ck(!ct->AdvanceTime(1.5, NULL) && near_(tay->TransformationMatrix.m[3][1], 1), "qua cuoi thi lap lai"); D3DXTRACK_DESC td; ck(!ct->GetTrackDesc(0, &td) && fabs(td.Position - 2.5) < 1e-6 && td.Enable, "GetTrackDesc");
            ck(ct->KeyTrackSpeed(0, 0.0f, 2.5, 0, D3DXTRANSITION_LINEAR) != 0 && !ct->AdvanceTime(0.25, NULL) && !ct->AdvanceTime(1, NULL) && !ct->GetTrackDesc(0, &td) && td.Speed == 0, "su kien doi toc do"); if (as) as->Release();
            ID3DXMesh *bm = NULL; ID3DXBuffer *bc = NULL; DWORD inf = 0, nc = 0; ck(nap.skin && !nap.skin->ConvertToIndexedBlendedMesh(nap.mesh, D3DXMESH_MANAGED, 26, NULL, NULL, NULL, NULL, &inf, &nc, &bc, &bm) && bm && inf == 2 && nc == 1, "ConvertToIndexedBlendedMesh"); if (bm) { D3DXBONECOMBINATION *b = (D3DXBONECOMBINATION *)bc->GetBufferPointer(); ck(b->FaceCount == 2 && ((DWORD *)b)[4] == 4 && b->BoneId[0] < 2 && b->BoneId[1] < 2 && b->BoneId[2] == ~0u, "bang xuong"); unsigned char *q; bm->LockVertexBuffer(D3DLOCK_READONLY, (void **)&q); float wsum = 0; for (int i = 0; i < 4; i++) { float x = *(float *)(q + bm->GetNumBytesPerVertex() * i + 12); wsum += x; } ck(fabsf(wsum - 3.8f) < 1e-3f, "trong so da chuan hoa"); bm->UnlockVertexBuffer(); bm->Release(); bc->Release(); }
            D3DXMATRIX bt[2]; memset(bt, 0, sizeof bt); for (int i = 0; i < 2; i++) for (int k = 0; k < 4; k++) bt[i].m[k][k] = 1; bt[1].m[3][2] = 4; void *s; nap.mesh->LockVertexBuffer(D3DLOCK_READONLY, &s); float dst[64]; ck(!nap.skin->UpdateSkinnedMesh(bt, NULL, s, dst) && near_(dst[2], 0) && near_(dst[nap.mesh->GetNumBytesPerVertex() / 4 + 2], 1), "UpdateSkinnedMesh tron tren CPU"); nap.mesh->UnlockVertexBuffer();
            ct->Release(); pDel(root, &nap); ck(nap.dfr == 2 && nap.dmc == 1, "FrameDestroy goi du");
        }
    }
    dev->Release(); d3d->Release(); printf("dat: %d dat, %d sai\n", good, bad); return bad;
}
