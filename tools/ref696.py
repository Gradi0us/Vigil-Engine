"""Compile isolated HS/DS probes with the same readback harness as ref693."""
from pathlib import Path
import subprocess, sys

out=Path(sys.argv[1]).resolve()
base=(Path(__file__).resolve().parents[1]/"engine/guest/ref693.cpp").read_text()
for mode,partition,factors in [
    ("mixed","integer",(0,2.5)),("even","fractional_even",(2.5,0)),
    ("odd","fractional_odd",(0,3.5)),("off","integer",(0,0)),("both","fractional_even",(2.5,3.5)),("negative","integer",(-1,0)),("dual","fractional_odd",(0,3.5)),("dualoff","integer",(0,0))]:
    name="ref696"+mode
    src=base.replace("    outBuf.InterlockedOr(0,1u<<i);","").replace("    outBuf.InterlockedOr(12,1);","")
    dual=mode.startswith("dual")
    src=src.replace("outBuf.InterlockedOr(4,1u<<i);","outBuf.InterlockedAdd(4,2);" if dual else "")
    src=src.replace("Tess patch(InputPatch<Vertex,3> x)", "cbuffer Params:register(b2){ float4 factors[16]; }; Tess patch(InputPatch<Vertex,3> x,uint patchId:SV_PrimitiveID)")
    src=src.replace("t.inside=1.0","t.inside=factors[patchId].x").replace('partitioning("integer")',f'partitioning("{partition}")')
    src=src.replace("float4(i==2?3:-1,i==1?3:-1,0,1)", "float4((i%3==2?0.4:-1.0)+(i>=3?1.0:0.0),i%3==1?4:-1,0,1)")
    src=src.replace("if(full)pipeline(dev.Get(),ctx.Get(),false);","pipeline(dev.Get(),ctx.Get(),false);").replace("    else blocked++;","")
    src=src.replace("    c->Draw(3,0);\n#endif", """    float data[64]={};
    D3D11_BUFFER_DESC cbd={sizeof(data),D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    ComPtr<ID3D11Buffer> cb;
    TRY(d->CreateBuffer(&cbd,nullptr,&cb));
    c->HSSetConstantBuffers(2,1,cb.GetAddressOf());
    c->UpdateSubresource(cb.Get(),0,nullptr,data,0,0);
    c->Draw(6,0);
    data[0]=FACTOR_A; data[4]=FACTOR_B;
    c->UpdateSubresource(cb.Get(),0,nullptr,data,0,0);
    c->DrawInstanced(6,2,0,0);
    const UINT args[]={6,3,0,0};
    D3D11_BUFFER_DESC ad={sizeof(args),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    D3D11_SUBRESOURCE_DATA init={args,0,0};
    ComPtr<ID3D11Buffer> indirect;
    TRY(d->CreateBuffer(&ad,&init,&indirect));
    c->DrawInstancedIndirect(indirect.Get(),0);
#endif""".replace("FACTOR_A",str(factors[0])).replace("FACTOR_B",str(factors[1])))
    mask=(5 if factors[0]>0 else 0)|(10 if factors[1]>0 else 0)
    src=src.replace("7,7,1,1,15,255,0,0",f"0,{72 if dual else 0},{int(bool(mask))},0,{mask},255,0,0")
    src=src.replace("    UINT expected[]", '    printf("QA696 hs=%u ds=%u pixels=%u\\n",((UINT*)m.pData)[1],((UINT*)m.pData)[2],((UINT*)m.pData)[4]);\n    UINT expected[]')
    src=src.replace("shader693.h",name+".h")
    assert "DrawInstanced(6,2" in src and "QA696" in src
    (out/(name+".cpp")).write_text(src)
    for gen in (True,False):
        target=name+("gen" if gen else "")
        cmd=["cl","/nologo","/O2","/W4","/WX","/MT","/EHsc","/I.",name+".cpp","/Fo"+target+".obj","/Fe"+target+".exe"]
        cmd+=["/DGENERATE693","d3dcompiler.lib"] if gen else ["d3d11.lib"]
        subprocess.run(cmd,cwd=out,check=True)
        with (out/(name+(".h" if gen else ".txt"))).open("wb") as f:
            subprocess.run([out/(target+".exe")],stdout=f,check=True)
