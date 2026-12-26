// ABI VK_EXT_device_generated_commands theo vk.xml, kể cả NDK thiếu khai báo.
typedef struct { u32 tag; void *next; u32 pipelines, shaders, sequences, tokens, offset, stride, modes, stages, binding, shader_binding, xfb, multi; } GenProps;
typedef struct { u32 tag; void *next; u32 kind; const u32 *data; u32 offset; } GenToken;
typedef struct { u32 tag; void *next; u32 flags, stages, stride; VkPipelineLayout layout; u32 count; const GenToken *tokens; } GenLayout;
typedef struct { u32 tag; void *next; VkPipeline pipeline; } GenPipe;
typedef struct { u32 tag; void *next; u64 set, layout; u32 sequences, draws; } GenMem;
typedef struct { u32 tag; void *next; u32 stages; u64 set,layout,address,size,scratch,bytes; u32 sequences; u64 counter; u32 draws; } GenInfo;
typedef VkResult (VKAPI_PTR *GenCreate)(VkDevice,const GenLayout *,const VkAllocationCallbacks *,u64 *);
typedef void (VKAPI_PTR *GenNeeds)(VkDevice,const GenMem *,VkMemoryRequirements2 *);
typedef void (VKAPI_PTR *GenRun)(VkCommandBuffer,VkBool32,const GenInfo *);
static bool generated_draw(List *l,Sig *s,u32 most,Res *b,u64 off,Res *cr,u64 coff) {
    VKL; Pso *p=l->pso;
    if (!opt_on(OPT_GPU_INDIRECT) || !dev_ext(v,"VK_EXT_device_generated_commands") ||
        !p || p->mesh || p->compute || p->so || !p->stages || !l->root[0] || s->kind>1 ||
        (off&3) || (cr && (coff&3)) || (u64)most*s->stride>b->d.w-off) return false;
    GenCreate create=(GenCreate)v->vkGetDeviceProcAddr(v->h,"vkCreateIndirectCommandsLayoutEXT");
    GenNeeds needs=(GenNeeds)v->vkGetDeviceProcAddr(v->h,"vkGetGeneratedCommandsMemoryRequirementsEXT");
    GenRun run=(GenRun)v->vkGetDeviceProcAddr(v->h,"vkCmdExecuteGeneratedCommandsEXT");
    if (!create || !needs || !run || !v->vkGetDeviceProcAddr(v->h,"vkDestroyIndirectCommandsLayoutEXT")) return false;
    GenProps props={.tag=1000572001};
    VkPhysicalDeviceProperties2 info={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,.pNext=&props};
    v->vkGetPhysicalDeviceProperties2(v->phys,&info);
    if ((p->stages&~props.stages) || most>props.sequences || s->stride>props.stride || s->nargs>props.tokens) return false;
    GenToken tokens[32]; u32 dxgi=2,seen=0; bool ib=false;
    for (u32 i=0;i<s->nargs;i++) {
        u32 kind=s->args[i][0], slot=s->args[i][1];
        if (16*i>props.offset) return false;
        tokens[i]=(GenToken){.tag=1000572007,.offset=16*i};
        if (i+1==s->nargs) tokens[i].kind=s->kind?5:6;
        else if (kind==3 && slot<v->props.limits.maxVertexInputBindings && !(seen&(1u<<slot))) {
            tokens[i].kind=4; tokens[i].data=s->args[i]+1; seen|=1u<<slot;
        } else if (kind==4 && s->kind==1 && !ib && (props.modes&2)) {
            tokens[i].kind=3; tokens[i].data=&dxgi; ib=true;
        } else return false;
    }
    if (s->off!=16*(s->nargs-1)) return false;
    GenLayout desc={.tag=1000572006,.stages=p->stages,.stride=s->stride,.count=s->nargs,.tokens=tokens};
    static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
    LOCK(mu);
    if (!s->generated) {
        u64 candidate=0;
        if (!create(v->h,&desc,NULL,&candidate)) { s->generated=candidate; s->stages=p->stages; }
    }
    u64 layout=s->stages==p->stages?s->generated:0;
    UNLOCK(mu);
    if (!layout) return false;
    GenPipe pipe={.tag=1000572013,.pipeline=pipe_get(p->pp)};
    if (!pipe.pipeline) return false;
    GenMem request={.tag=1000572002,.next=&pipe,.layout=layout,.sequences=most};
    VkMemoryRequirements2 req={.sType=VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    needs(v->h,&request,&req);
    VkMemoryRequirements m=req.memoryRequirements;
    GenInfo g={.tag=1000572004,.next=&pipe,.stages=p->stages,.layout=layout,.address=b->va+off,
        .size=(u64)most*s->stride,.sequences=most,.counter=cr?cr->va+coff:0};
    if (m.size) {
        if (!m.alignment || m.size>1ull<<32 || m.alignment>1ull<<30) return false;
        Res *t=tmp_get(l,m.size+m.alignment,5);
        if (!t || !(m.memoryTypeBits&(1u<<t->mem.type))) return false;
        g.scratch=align_up(t->va,m.alignment); g.bytes=m.size;
    }
    outside(l); full_barrier(v,l->cb);
    if (!prep_draw(l,s->kind && !ib)) return false;
    run(l->cb,VK_FALSE,&g);
    l->vb_lo=0; l->vb_hi=32; l->ib_dirty=true; l->dyn_dirty=true;
    opt_count(OPT_GPU_INDIRECT,most); return true;
}
