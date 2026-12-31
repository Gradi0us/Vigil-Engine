#pragma once
#include "d3d_spv.h"

// Mỗi vị trí thật chiếm một vec4 liên tiếp trong scratch, kể cả khi DXBC có lỗ.
// HS, GS và PS của SM5 dùng vec4 cho cả thanh ghi số nguyên (PS dùng Flat).
typedef struct {
    u32 mask;
    u8 position, count[2], lane[2][8];
} VsReplayLayout;

static bool vs_replay_layout(const Shader *s, VsReplayLayout *l) {
    memset(l,0,sizeof *l);
    l->position=255;
    if (s->out_n<=0 || s->out_n>64) return false;
    for (int k=0;k<s->out_n;k++) {
        const ShElem *e=&s->out[k];
        if (e->reg>=32 || e->stream || !e->mask || e->mask>15) return false;
        l->mask |= 1u<<e->reg;
        if (!e->sysval) continue;
        if (e->type!=3 || e->sysval>3) return false;
        if (e->sysval==1) {
            if (l->position!=255 || e->mask!=15) return false;
            l->position=e->reg;
        } else {
            u32 t=e->sysval-2;
            for (int j=0;j<4;j++) if (e->mask & (1u<<j)) {
                if (l->count[t]>=8) return false;
                l->lane[t][l->count[t]++]=(u8)(4*e->reg+j);
            }
        }
    }
    return l->position!=255 && l->count[0]+l->count[1]<=8 && __builtin_popcount(l->mask)==s->replay_regs;
}

static u32 vs_replay_block(Spv *m,u32 t,u32 binding) {
    u32 block=spv_id(m);
    SPV_OP(m,SPV_GLOBALS,SpvOpTypeStruct,block,t);
    SPV_DECO(m,block,SpvDecorationBlock);
    SPV_DECO_M(m,block,0,SpvDecorationOffset,0);
    if (!binding) return spv_var(m,SpvStorageClassPushConstant,block);
    u32 v=spv_var(m,SpvStorageClassStorageBuffer,block);
    SPV_DECO(m,v,SpvDecorationDescriptorSet,1);
    SPV_DECO(m,v,SpvDecorationBinding,binding);
    SPV_DECO(m,v,SpvDecorationNonWritable);
    return v;
}

// Không chạy lại mã có tác dụng phụ. VS chỉ lấy kết quả từ compute và
// khôi phục đúng BuiltIn và Location trước khi raster hoặc chuyển sang HS/GS.
static u32 *vs_replay_code(const VsReplayLayout *l,bool indirect,size_t *words) {
    Spv module,*m=&module;
    spv_begin(m);
    u32 u=spv_int(m,32,false), i=spv_int(m,32,true), f=spv_float(m,32), f4=spv_vec(m,f,4);
    u32 zero=spv_u(m,0), count=(u32)__builtin_popcount(l->mask);
    u32 array=SPV_TYPE(m,SpvOpTypeRuntimeArray,f4);
    SPV_DECO(m,array,SpvDecorationArrayStride,16);
    u32 data=vs_replay_block(m,array,32), args=vs_replay_block(m,u,indirect?33:0);
    u32 vertex=spv_var(m,SpvStorageClassInput,i), instance=spv_var(m,SpvStorageClassInput,i);
    SPV_DECO(m,vertex,SpvDecorationBuiltIn,SpvBuiltInVertexIndex);
    SPV_DECO(m,instance,SpvDecorationBuiltIn,SpvBuiltInInstanceIndex);
    u32 position=spv_var(m,SpvStorageClassOutput,f4), point=spv_var(m,SpvStorageClassOutput,f);
    SPV_DECO(m,position,SpvDecorationBuiltIn,SpvBuiltInPosition);
    SPV_DECO(m,position,SpvDecorationInvariant);
    SPV_DECO(m,point,SpvDecorationBuiltIn,SpvBuiltInPointSize);
    u32 fn=spv_id(m), v=spv_void(m);
    u32 iface[4+6+32+2]={SpvExecutionModelVertex,fn,0x6e69616d,0,data,args,vertex,instance,position,point};
    int n=10;
    SPV_OP(m,SPV_CODE,SpvOpFunction,v,fn,SpvFunctionControlMaskNone,SPV_TYPE(m,SpvOpTypeFunction,v));
    SPV_OP(m,SPV_CODE,SpvOpLabel,spv_id(m));
    u32 pu=spv_ptr(m,indirect?SpvStorageClassStorageBuffer:SpvStorageClassPushConstant,u);
    u32 vertices=SPV_VAL(m,SpvOpLoad,u,SPV_VAL(m,SpvOpAccessChain,pu,args,zero));
    u32 row=SPV_VAL(m,SpvOpIMul,u,SPV_VAL(m,SpvOpBitcast,u,SPV_VAL(m,SpvOpLoad,i,instance)),vertices);
    u32 id=SPV_VAL(m,SpvOpIAdd,u,row,SPV_VAL(m,SpvOpBitcast,u,SPV_VAL(m,SpvOpLoad,i,vertex)));
    u32 base=SPV_VAL(m,SpvOpIMul,u,id,spv_u(m,count));
    u32 ptr=spv_ptr(m,SpvStorageClassStorageBuffer,f4), value[32]={0}, at=0;
    for (u32 bits=l->mask;bits;bits&=bits-1) {
        u32 reg=(u32)__builtin_ctz(bits), out=spv_var(m,SpvStorageClassOutput,f4);
        iface[n++]=out;
        SPV_DECO(m,out,SpvDecorationLocation,reg);
        u32 ix=SPV_VAL(m,SpvOpIAdd,u,base,spv_u(m,at++));
        value[reg]=SPV_VAL(m,SpvOpLoad,f4,SPV_VAL(m,SpvOpAccessChain,ptr,data,zero,ix));
        SPV_OP(m,SPV_CODE,SpvOpStore,out,value[reg]);
    }
    SPV_OP(m,SPV_CODE,SpvOpStore,position,value[l->position]);
    SPV_OP(m,SPV_CODE,SpvOpStore,point,spv_f(m,1));
    // Dùng cùng dạng BuiltIn với d3d_sm5.c để d3d_clip.c có thể hạ trên Mali.
    for (int t=0;t<2;t++) if (l->count[t]) {
        spv_cap(m,t?SpvCapabilityCullDistance:SpvCapabilityClipDistance);
        u32 distances=SPV_TYPE(m,SpvOpTypeArray,f,spv_u(m,l->count[t]));
        u32 out=spv_var(m,SpvStorageClassOutput,distances);
        iface[n++]=out;
        SPV_DECO(m,out,SpvDecorationBuiltIn,t?SpvBuiltInCullDistance:SpvBuiltInClipDistance);
        for (u32 j=0;j<l->count[t];j++) {
            u32 lane=l->lane[t][j];
            u32 scalar=SPV_VAL(m,SpvOpCompositeExtract,f,value[lane/4],lane%4);
            u32 dest=SPV_VAL(m,SpvOpAccessChain,spv_ptr(m,SpvStorageClassOutput,f),out,spv_u(m,j));
            SPV_OP(m,SPV_CODE,SpvOpStore,dest,scalar);
        }
    }
    spv_op(m,SPV_CODE,SpvOpReturn,0,NULL);
    spv_op(m,SPV_CODE,SpvOpFunctionEnd,0,NULL);
    spv_op(m,SPV_ENTRY,SpvOpEntryPoint,n,iface);
    return spv_finish(m,words);
}
