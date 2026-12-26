// Hai guest phát cùng chuỗi trạng thái. Nén theo dải để so đủ 64x64 điểm.
static void ff_pixels(int frame) {
    printf("FF %d", frame);
    DWORD last = px[0][0];
    int count = 0;
    for (auto &row : px) for (DWORD c : row) {
        if (c != last) {
            printf(" %d:%08lx", count, (unsigned long)last);
            last = c; count = 0;
        }
        count++;
    }
    printf(" %d:%08lx\n", count, (unsigned long)last);
}

static void ff_compare() {
    DWORD seed = 0x9138ab67;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    LARGE_INTEGER hz, start, end;
    if (!QueryPerformanceFrequency(&hz) || !hz.QuadPart) { check(false, "QPC"); return; }
    LONGLONG worst = 0;
    int peak = 0;
    fresh();
#if DIRECT3D_VERSION >= 0x0900
    IDirect3DTexture9 *tex = NULL;
    OK(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, NULL));
#else
    IDirect3DTexture8 *tex = NULL;
    OK(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex));
#endif
    if (!tex) return;
    D3DLOCKED_RECT l;
    if (FAILED(tex->LockRect(0, &l, NULL, 0))) { tex->Release(); check(false, "LockRect"); return; }
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
        ((DWORD *)((BYTE *)l.pBits + y*l.Pitch))[x] = (rnd() << 8) | (rnd() & 255);
    tex->UnlockRect(0);
    auto stage = [&](int j, D3DTEXTURESTAGESTATETYPE t, DWORD v) { OK(dev->SetTextureStageState(j, t, v)); };
    const DWORD args[] = { D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTA_TFACTOR, D3DTA_CURRENT,
        D3DTA_TEXTURE | D3DTA_COMPLEMENT, D3DTA_DIFFUSE | D3DTA_ALPHAREPLICATE,
        D3DTA_TFACTOR | D3DTA_COMPLEMENT, D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE };
    for (int j = 0; j < 8; j++) {
        OK(dev->SetTexture(j, tex));
        stage(j, D3DTSS_TEXCOORDINDEX, 0);
    }
    rs(D3DRS_ZENABLE, FALSE);
    for (int frame = 0; frame < 232; frame++) {
        bool extra = frame >= 200;
        QueryPerformanceCounter(&start);
        OK(dev->Clear(0, NULL, D3DCLEAR_TARGET, 0xff123456, 1, 0));
        rs(D3DRS_TEXTUREFACTOR, rnd() | 0x80000000);
        rs(D3DRS_ALPHATESTENABLE, frame % 3 == 0);
        rs(D3DRS_ALPHAREF, rnd() & 255);
        rs(D3DRS_ALPHAFUNC, 1 + rnd() % 8);
        int stages = extra ? 8 : 2;
        for (int j = 0; j < stages; j++) {
            // 20 phép x 8 đối số x 2 đối số, không lặp khóa trong 200 khung.
            stage(j, D3DTSS_COLOROP, extra ? 2 + (frame + j) % 25 : j ? 2 + rnd()%20 : 2 + frame%20);
            stage(j, D3DTSS_COLORARG1, args[j ? rnd()%8 : frame/20%8]);
            stage(j, D3DTSS_COLORARG2, args[j ? rnd()%8 : frame/160]);
            stage(j, D3DTSS_COLORARG0, args[rnd()%8]);
            stage(j, D3DTSS_ALPHAOP, 2 + rnd()%10);
            stage(j, D3DTSS_ALPHAARG1, args[rnd()%8]);
            stage(j, D3DTSS_ALPHAARG2, args[rnd()%8]);
            stage(j, D3DTSS_RESULTARG, j + 1 < stages && rnd()%4 == 0 ? D3DTA_TEMP : D3DTA_CURRENT);
        }
        if (!extra) quad(0, 0, 64, 64, .5f, rnd() | 0x60000000);
        else {
            rs(D3DRS_LIGHTING, TRUE);
            rs(D3DRS_FOGENABLE, frame & 1);
            rs(D3DRS_FOGVERTEXMODE, 1 + frame%3);
            rs(D3DRS_FOGCOLOR, 0xff226688);
            rs(D3DRS_FOGEND, fd(1));
            rs(D3DRS_POINTSPRITEENABLE, frame & 2);
            rs(D3DRS_POINTSIZE, fd(24));
            float plane[4] = { 1, 0, 0, .2f };
            OK(dev->SetClipPlane(0, plane));
            rs(D3DRS_CLIPPLANEENABLE, (frame >> 2) & 1);
            for (int i = 0; i < 8; i++) {
#if DIRECT3D_VERSION >= 0x0900
                D3DLIGHT9 light = {};
#else
                D3DLIGHT8 light = {};
#endif
                light.Type = (D3DLIGHTTYPE)(1 + rnd()%3);
                light.Diffuse.r = light.Diffuse.g = light.Diffuse.b = .12f;
                light.Direction.z = 1; light.Position.z = -1;
                light.Attenuation0 = 1; light.Range = 10;
                light.Theta = .5f; light.Phi = 2; light.Falloff = 1;
                OK(dev->SetLight(i, &light)); OK(dev->LightEnable(i, TRUE));
                D3DMATRIX m = {};
                m._11 = m._22 = m._33 = m._44 = 1; m._41 = .25f; m._43 = 1;
                OK(dev->SetTransform((D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0+i), &m));
                stage(i, D3DTSS_TEXTURETRANSFORMFLAGS, (frame+i)%3 == 0 ? 0 : (frame+i)%3 == 1 ? 2 : 3|256);
            }
            struct V { float x,y,z,nx,ny,nz; DWORD c; float u,v; };
            V v[] = {{0,0,.5f,0,0,-1,0xff776655,.5f,.5f}, {-1,-1,.5f,0,0,-1,0xff778899,0,1},
                     {0,1,.5f,0,0,-1,0xff778899,.5f,0}, {1,-1,.5f,0,0,-1,0xff778899,1,1}};
            DWORD fvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
#if DIRECT3D_VERSION >= 0x0900
            OK(dev->SetFVF(fvf));
#else
            OK(dev->SetVertexShader(fvf));
#endif
            if (frame & 2) OK(dev->DrawPrimitiveUP(D3DPT_POINTLIST, 1, v, sizeof(V)));
            else OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v+1, sizeof(V)));
        }
        OK(dev->EndScene());
        read_rt();
        OK(dev->Present(NULL, NULL, NULL, NULL));
        QueryPerformanceCounter(&end);
        ff_pixels(frame);
        if (!extra && end.QuadPart-start.QuadPart > worst) { worst = end.QuadPart-start.QuadPart; peak = frame; }
        OK(dev->BeginScene());
    }
    printf("FFMAX 200 %d %.3f ms\n", peak, 1000.0*worst/hz.QuadPart);
    for (int j = 0; j < 8; j++) dev->SetTexture(j, NULL);
    tex->Release();
}
