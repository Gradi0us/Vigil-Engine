"""Compile isolated HS/DS probes with the same readback harness as ref693."""
from pathlib import Path
import subprocess, sys

out=Path(sys.argv[1]).resolve()
base=(Path(__file__).resolve().parents[1]/"engine/guest/ref693.cpp").read_text()
for mode in ("mask","count","patch","domain","culled","both","zero","four"):
    name="ref695"+mode
    src=base.replace("    outBuf.InterlockedOr(0,1u<<i);","").replace("    outBuf.InterlockedOr(12,1);","")
    hs={"mask":"outBuf.InterlockedOr(4,1u<<i);","count":"outBuf.InterlockedAdd(4,2);",
        "culled":"outBuf.InterlockedAdd(4,2);"}.get(mode,"")
    if mode in ("both","zero","four"): hs="outBuf.InterlockedAdd(4,2);"
    src=src.replace("outBuf.InterlockedOr(4,1u<<i);",hs)
    src=src.replace("outBuf.InterlockedOr(8,1);","outBuf.InterlockedOr(8,1);" if mode in ("domain","both","zero","four") else "")
    if mode=="patch":
        src=src.replace("    Tess t;","    outBuf.InterlockedAdd(4,1); Tess t;")
    if mode=="four": src=src.replace("t.inside=1.0","t.inside=4.0")
    if mode in ("culled","zero"):
        src=src.replace("t.inside=1.0","t.inside=0.0")
    src=src.replace("if(full)pipeline(dev.Get(),ctx.Get(),false);","pipeline(dev.Get(),ctx.Get(),false);").replace("    else blocked++;","")
    src=src.replace("    c->Draw(3,0);\n#endif", """    c->Draw(3,0);
    c->DrawInstanced(6,2,0,0);
    const UINT args[]={6,3,0,0};
    D3D11_BUFFER_DESC ad={sizeof(args),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    D3D11_SUBRESOURCE_DATA init={args,0,0};
    ComPtr<ID3D11Buffer> indirect;
    TRY(d->CreateBuffer(&ad,&init,&indirect));
    c->DrawInstancedIndirect(indirect.Get(),0);
#endif""")
    value=dict(mask=7,count=66,patch=11,domain=0,culled=66,both=66,zero=66,four=66)[mode]
    src=src.replace("7,7,1,1,15,255,0,0",f"0,{value},{int(mode in ('domain','both','four'))},0,{0 if mode in ('culled','zero') else 15},255,0,0")
    src=src.replace("    UINT expected[]", '    printf("QA695 hs=%u ds=%u pixels=%u\\n",((UINT*)m.pData)[1],((UINT*)m.pData)[2],((UINT*)m.pData)[4]);\n    UINT expected[]')
    src=src.replace("shader693.h",name+".h")
    assert "DrawInstanced(6,2" in src and "QA695" in src
    (out/(name+".cpp")).write_text(src)
    for gen in (True,False):
        target=name+("gen" if gen else "")
        cmd=["cl","/nologo","/O2","/W4","/WX","/MT","/EHsc","/I.",name+".cpp","/Fo"+target+".obj","/Fe"+target+".exe"]
        cmd+=["/DGENERATE693","d3dcompiler.lib"] if gen else ["d3d11.lib"]
        subprocess.run(cmd,cwd=out,check=True)
        with (out/(name+(".h" if gen else ".txt"))).open("wb") as f:
            subprocess.run([out/(target+".exe")],stdout=f,check=True)
