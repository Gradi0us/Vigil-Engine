"""Compile isolated HS/DS probes with the same readback harness as ref693."""
from pathlib import Path
import subprocess, sys

out=Path(sys.argv[1]).resolve()
base=(Path(__file__).resolve().parents[1]/"engine/guest/ref693.cpp").read_text()
for mode,partition in [("integer","integer"),("even","fractional_even"),("odd","fractional_odd"),("split","fractional_even")]:
    name="ref697"+mode
    src=base.replace("    outBuf.InterlockedOr(0,1u<<i);","").replace("    outBuf.InterlockedOr(12,1);","")
    dual=True
    src=src.replace("outBuf.InterlockedOr(4,1u<<i);","outBuf.InterlockedAdd(4,2);" if dual else "")
    src=src.replace("Tess patch(InputPatch<Vertex,3> x)", "cbuffer Params:register(b2){ float4 factors[16]; }; Tess patch(InputPatch<Vertex,3> x,uint patchId:SV_PrimitiveID)")
    src=src.replace("t.edges[0]=t.edges[1]=t.edges[2]=t.inside=1.0","t.edges[0]=factors[patchId].x; t.edges[1]=factors[patchId].y; t.edges[2]=factors[patchId].z; t.inside=factors[patchId].w").replace('partitioning("integer")',f'partitioning("{partition}")')
    src=src.replace("float4(i==2?3:-1,i==1?3:-1,0,1)", "float4((i%3==2?0.4:-1.0)+(i>=3?1.0:0.0),i%3==1?4:-1,0,1)")
    src=src.replace("if(full)pipeline(dev.Get(),ctx.Get(),false);","pipeline(dev.Get(),ctx.Get(),false);").replace("    else blocked++;","")
    src=src.replace("    c->Draw(3,0);\n#endif", """    float data[64]={};
    D3D11_BUFFER_DESC cbd={sizeof(data),D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    ComPtr<ID3D11Buffer> cb;
    TRY(d->CreateBuffer(&cbd,nullptr,&cb));
    c->HSSetConstantBuffers(2,1,cb.GetAddressOf());
    const UINT args[]={6,3,0,0, 6,2,0,0,0};
    D3D11_BUFFER_DESC ad={sizeof(args),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    D3D11_SUBRESOURCE_DATA init={args,0,0};
    ComPtr<ID3D11Buffer> indirect,ib;
    TRY(d->CreateBuffer(&ad,&init,&indirect));
    const UINT indices[]={0,1,2,3,4,5};
    ad.ByteWidth=sizeof(indices);ad.BindFlags=D3D11_BIND_INDEX_BUFFER;ad.MiscFlags=0;init.pSysMem=indices;
    TRY(d->CreateBuffer(&ad,&init,&ib));
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    const UINT masks[]={15,5,10,0,0,10,5,15};
    for(UINT test=0;test<8;test++){
        for(UINT patch=0;patch<2;patch++){
            float *f=data+patch*4;
            f[0]=2.5f; f[1]=3.5f; f[2]=4.5f; f[3]=2;
            if(!(masks[test]&(patch?10:5))) f[(test+patch)%3]=test%2?0.0f:-1.0f;
        }
        c->UpdateSubresource(cb.Get(),0,nullptr,data,0,0);
        c->ClearUnorderedAccessViewUint(u.Get(),zero);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,u.GetAddressOf(),nullptr);
        switch(test%4){
            case 0:c->Draw(6,0);break;
            case 1:c->DrawInstanced(6,2,0,0);break;
            case 2:c->DrawInstancedIndirect(indirect.Get(),0);break;
            case 3:c->DrawIndexedInstancedIndirect(indirect.Get(),16);break;
        }
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,&none,nullptr);
        c->CopyResource(staging.Get(),b.Get());
        D3D11_MAPPED_SUBRESOURCE r={};
        TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&r));
        const UINT *v=(UINT*)r.pData;
        const UINT instances[]={1,2,3,2};
        printf("QA697 draw=%u hs=%u ds=%u pixels=%u\\n",test,v[1],v[2],v[4]);
        check(v[1]==12*instances[test%4],"hs",test);
        check(v[2]==(masks[test]?1u:0u),"ds",test);
        check(v[4]==masks[test],"pixels",test);
        c->Unmap(staging.Get(),0);
    }
#endif""")
    src=src.replace("7,7,1,1,15,255,0,0","0,24,1,0,15,255,0,0")
    src=src.replace("shader693.h",name+".h")
    if mode=="split":
        src=src.replace("RWByteAddressBuffer outBuf:register(u63);","RWByteAddressBuffer outBuf:register(u63); RWByteAddressBuffer control:register(u62);")
        src=src.replace("outBuf.InterlockedAdd(4,2);","control.InterlockedAdd(4,2);")
        src=src.replace("float data[64]={};","""float data[128]={};
    ComPtr<ID3D11Buffer> separate;
    ComPtr<ID3D11UnorderedAccessView> other;
    bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;bd.CPUAccessFlags=0;
    TRY(d->CreateBuffer(&bd,nullptr,&separate));
    TRY(d->CreateUnorderedAccessView(separate.Get(),&ud,&other));""")
        src=src.replace("c->HSSetConstantBuffers(2,1,cb.GetAddressOf());","UINT offset=16,length=16; c->HSSetConstantBuffers1(2,1,cb.GetAddressOf(),&offset,&length);")
        src=src.replace("float *f=data+patch*4;","float *f=data+64+patch*4;")
        src=src.replace("        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,u.GetAddressOf(),nullptr);","""        c->ClearUnorderedAccessViewUint(other.Get(),zero);
        ID3D11UnorderedAccessView *pair[]={other.Get(),u.Get()};
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,62,2,pair,nullptr);""")
        src=src.replace("View *none=nullptr;","View *none[2]={};").replace("63,1,&none,nullptr","62,2,none,nullptr")
        src=src.replace('        check(v[1]==12*instances[test%4],"hs",test);','        check(v[1]==0,"isolated",test);')
        src=src.replace("        c->Unmap(staging.Get(),0);\n    }\n#endif","""        c->Unmap(staging.Get(),0);
        c->CopyResource(staging.Get(),separate.Get());
        TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&r));
        v=(UINT*)r.pData;
        check(v[1]==12*instances[test%4] && !v[2] && !v[4],"separate",test);
        printf("QA697 separate=%u count=%u\\n",test,v[1]);
        c->Unmap(staging.Get(),0);
    }
#endif""")
        src=src.replace("0,24,1,0,15,255,0,0","0,0,1,0,15,255,0,0")
        assert "QA697 separate" in src and "62,2,pair" in src
    assert "QA697" in src and "t.edges[2]=factors" in src
    (out/(name+".cpp")).write_text(src)
    for gen in (True,False):
        target=name+("gen" if gen else "")
        cmd=["cl","/nologo","/O2","/W4","/WX","/MT","/EHsc","/I.",name+".cpp","/Fo"+target+".obj","/Fe"+target+".exe"]
        cmd+=["/DGENERATE693","d3dcompiler.lib"] if gen else ["d3d11.lib"]
        subprocess.run(cmd,cwd=out,check=True)
        with (out/(name+(".h" if gen else ".txt"))).open("wb") as f:
            subprocess.run([out/(target+".exe")],stdout=f,check=True)
