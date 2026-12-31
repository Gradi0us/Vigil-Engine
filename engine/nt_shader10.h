// Ghép sau bộ dịch và bộ đọc DXBC của nt_d3dc.c.
extern u32 d10_shader_level(void *device) __attribute__((weak));
static u64 profile10(Cpu *c,int stage) {
    static const char *const profiles[][3]={
        {"vs_4_0_level_9_1","ps_4_0_level_9_1",NULL},
        {"vs_4_0_level_9_3","ps_4_0_level_9_3",NULL},
        {"vs_4_0","ps_4_0","gs_4_0"},
        {"vs_4_1","ps_4_1","gs_4_1"}
    };
    if (!arg(c,0) || !d10_shader_level) return 0;
    u32 level=d10_shader_level(P(void,0));
    return (u64)profiles[level>=0xa100?3:level>=0xa000?2:level>=0x9300?1:0][stage];
}
F(vs10_profile) { return profile10(c,0); }
F(ps10_profile) { return profile10(c,1); }
F(gs10_profile) { return profile10(c,2); }
F(compile10) {
    return do_compile(P(char,0),arg(c,1),P(char,2),P(MacroIn,3),P(void,4),
        P(char,5),P(char,6),U32(7),false,P(void*,8),P(void*,9));
}
F(qi10) {
    static const Guid iid={0xd40e20b6,0xf8f7,0x42ad,{0xab,0x20,0x4b,0xaf,0x8f,0x15,0xdf,0xaa}};
    if (!arg(c,2)) return E_POINTER;
    *P(void*,2)=NULL;
    if (!arg(c,1) || (!guid_eq(P(Guid,1),&iid) && !guid_eq(P(Guid,1),&iid_unk))) return E_NOINTERFACE;
    *P(Rf*,2)=P(Rf,0); rf_add(c); return 0;
}
// Không để phần đuôi của mô tả D3D11 ghi tràn bộ nhớ D3D10.
static u64 desc10(Cpu *c,ApiFn fn,int slot,size_t size) {
    u64 buf[24]={0};
    void *out=P(void,slot);
    if (!out) return E_INVALIDARG;
    Cpu temp=*c;
    temp.r[slot==1?RDX:R8]=(u64)buf;
    u64 hr=fn(&temp);
    if (!hr) memcpy(out,buf,size);
    return hr;
}
F(shader10_desc) { return desc10(c,rf_desc,1,16+26*4); }
F(var10_desc) { return desc10(c,var_desc,1,32); }
F(type10_desc) { return desc10(c,ty_desc,1,28); }
F(input10_desc) { return desc10(c,rf_in,2,32); }
F(output10_desc) { return desc10(c,rf_out,2,32); }
F(reflect10) {
    static const ApiFn methods[]={qi10,rf_add,rf_rel,shader10_desc,rf_cb_i,rf_cb_n,rf_bind,input10_desc,output10_desc};
    static const ApiFn buffers[]={cb_desc,cb_var_i,cb_var_n};
    static const ApiFn variables[]={var10_desc,var_type};
    static const ApiFn types[]={type10_desc,ty_mem_i,ty_mem_n,ty_mem_nm};
    Rf **out=P(Rf*,2);
    if (!out) return E_INVALIDARG;
    Cpu temp=*c;
    temp.r[R8]=(u64)&iid_unk; temp.r[R9]=(u64)out;
    u64 hr=a_reflect(&temp);
    if (hr) return hr;
    Rf *r=*out;
    r->vt=com_vtable("ID3D10ShaderReflection",methods,COUNT(methods));
    r->none_cb.vt=com_vtable("ID3D10ShaderReflectionConstantBuffer",buffers,COUNT(buffers));
    r->none_var.vt=com_vtable("ID3D10ShaderReflectionVariable",variables,COUNT(variables));
    r->none_ty.vt=com_vtable("ID3D10ShaderReflectionType",types,COUNT(types));
    return 0;
}
#define SHADER10(d) \
    {d,"D3D10PreprocessShader",a_preprocess,NULL}, \
    {d,"D3D10CompileShader",compile10,NULL},{d,"D3D10ReflectShader",reflect10,NULL}, \
    {d,"D3D10DisassembleShader",a_disasm,NULL},{d,"D3D10GetShaderDebugInfo",a_debug,NULL}, \
    {d,"D3D10GetInputSignatureBlob",a_in_sig,NULL},{d,"D3D10GetOutputSignatureBlob",a_out_sig,NULL}, \
    {d,"D3D10GetInputAndOutputSignatureBlob",a_io_sig,NULL}, \
    {d,"D3D10GetVertexShaderProfile",vs10_profile,NULL},{d,"D3D10GetPixelShaderProfile",ps10_profile,NULL}, \
    {d,"D3D10GetGeometryShaderProfile",gs10_profile,NULL}
