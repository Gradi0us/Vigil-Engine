// Dùng chung vòng đời BHash và bộ băm của nt_core_crypt.h.
F(BCryptCreateMultiHash) {
    BAlg *alg=balg_get(arg(c,0));
    if (!alg) return NTS_HANDLE;
    if (!(alg->flags & 0x40) || !hash_size(alg->alg)) return NTS_NOTSUP;
    u32 count=U32(2);
    if (!arg(c,1)) return NTS_PARAM;
    *P(BHash*,1)=NULL;
    if (!count || count>65536 || (!arg(c,5) && U32(6)) ||
        (arg(c,3) && !U32(4)) || U32(7)) return NTS_PARAM;
    if (arg(c,3) && U32(4)<count*sizeof(BHash)) return NTS_SMALL;
    BHash *hashes=calloc(count,sizeof *hashes);
    if (!hashes) return NTS_NOMEM;
    mac_begin(&hashes->first,alg->alg,alg->mac,P(u8,5),U32(6));
    for (u32 i=0;i<count;i++) {
        hashes[i].magic=MG_HASH;
        hashes[i].reuse=true;
        hashes[i].first=hashes[i].now=hashes->first;
    }
    hashes->count=count;
    *P(BHash*,1)=hashes;
    return 0;
}
F(BCryptProcessMultiOperations) {
    BHash *hashes=bhash_get(arg(c,0));
    if (!hashes || !hashes->count) return NTS_HANDLE;
    u32 stride=wow_on?16:24;
    if (U32(1)!=1 || !arg(c,2) || !U32(3) || U32(3)%stride || U32(4)) return NTS_PARAM;
    for (u32 i=0;i<U32(3)/stride;i++) {
        u32 *p=(u32*)(P(u8,2)+i*stride);
        u64 data=p[2];
        if (!wow_on) data|=(u64)p[3]<<32;
        u32 n=p[wow_on?3:4];
        if (p[0]>=hashes->count || (!data && n)) return NTS_PARAM;
        BHash *h=hashes+p[0];
        if (p[1]==1) {
            if (n) hash_add(&h->now.in,(void*)data,n);
        } else if (p[1]==2 && n==hash_size(h->now.in.alg)) {
            mac_end(&h->now,(u8*)data); h->now=h->first;
        } else return NTS_PARAM;
    }
    return 0;
}
