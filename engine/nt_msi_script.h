// So sanh tung phan 16 bit, bo qua phan thu tu khi xet Upgrade.
static u64 version_number(const char *p, int count) {
    u64 v = 0;
    for (int i = 0; i < count; i++) {
        char *end;
        unsigned long n = strtoul(p, &end, 10);
        v = v << 16 | (n & 65535);
        p = *end == '.' ? end+1 : "";
    }
    return v;
}
static bool overwrite(Session *s, const char *path, const char *version) {
    Cpu *c = s->cpu;
    const char *mode = prop(s,"REINSTALLMODE");
    if (strchr(mode,'a')) return true;
    if (*mode && !strpbrk(mode,"oedc") && K32("GetFileAttributesA",(u64)path)!=0xffffffffu) return false;
    u32 n = CALL("version","GetFileVersionInfoSizeA",(u64)path,0);
    if (!n) return true;
    void *data = n <= 16777216 ? malloc(n) : NULL;
    u32 *v = NULL, len = 0;
    bool ok = data && CALL("version","GetFileVersionInfoA",(u64)path,0,n,(u64)data) &&
        CALL("version","VerQueryValueA",(u64)data,(u64)"\\",(u64)&v,(u64)&len) &&
        len >= 16 && (uintptr_t)v >= (uintptr_t)data && (uintptr_t)v-(uintptr_t)data <= n-16ull &&
        rd4(v)==0xfeef04bd;
    if (!ok) { free(data); s->failed=true; return false; }
    u64 old = ((u64)rd4(v+2)<<32) | rd4(v+3);
    free(data);
    if (!isdigit((unsigned char)*version)) {
        MTable *files=ms_table(s->db,"File");
        version=cell(files,lookup(files,version),4);
    }
    if (!*version) return false;
    u64 next=version_number(version,4);
    return strchr(mode,'d') ? next!=old : next>old || (next==old && strchr(mode,'e'));
}
#define MSI_INDEX "Software\\Vigil\\Installer\\"
static u32 membership(Session *s, const char *kind, const char *id, bool *shared) {
    if (!guid(id)) return 0;
    const char *key=join(s,MSI_INDEX "%s",kind), *code=prop(s,"ProductCode");
    char *old=reg_text(join(s,"2 %s",key),id), *p=old, *v=NULL;
    while (p && *p) {
        char *item=strsep(&p,";");
        if (guid(item) && !EQ(item,code)) v=v?join(s,"%s;%s",v,item):join(s,"%s",item);
    }
    free(old);
    if (shared) *shared=v!=NULL;
    if (!s->remove) v=v?join(s,"%s;%s",v,code):join(s,"%s",code);
    return registry(s,2,key,id,v);
}
static u32 clients(Session *s) {
    if (s->counted) return 0;
    s->counted=true;
    EACH(t,"Component") ROWS(t,i) if (component(s,C(0))) {
        bool shared=false;
        TRY(membership(s,"Components",C(1),&shared));
        if (shared && s->remove) set(s,join(s,"$%s",C(0)),"2");
    }
    return 0;
}
static u32 sequence(Session *s, bool ui);
static u32 remove_old(Session *s,const char *code) {
    if (s->upgrading || EQ(code,prop(s,"ProductCode"))) return 1603;
    char *path=product_path(code);
    if (!path) return 0;
    MHandle *h=NULL;
    u32 e=ms_open(path,SESSION,&h), id;
    free(path);
    if (e) return e;
    TRY(ms_publish(h,&id));
    obj_ref(&h->obj);
    Session *old=session(s->cpu,h);
    if (!old || !EQ(code,prop(old,"ProductCode"))) e=1605;
    else {
        old->handle=id; old->ui=2; old->remove=old->upgrading=true;
        set(old,"REMOVE","ALL"); set(old,"UILevel","2");
        set(old,"UPGRADINGPRODUCTCODE",prop(s,"ProductCode"));
        e=sequence(old,false);
        if (e==3010) { s->reboot=true; e=0; }
        if (!e && s->active) {
            Undo *u=save(s,OLD_PRODUCT,code);
            if (u) { u->child=h; h=NULL; }
            else e=8;
        }
        if (h) finish(old,e!=0);
    }
    if (h) { handle_close(id); obj_put(&h->obj); }
    return e;
}
static u32 related(Session *s,bool remove) {
    if (s->upgrading || s->remove) return 0;
    EACH(t,"Upgrade") ROWS(t,i) {
        unsigned a=atoi(C(4));
        if (!guid(C(0)) || !*C(6) || (remove && (a&2))) continue;
        char *codes=reg_text("2 " MSI_INDEX "Upgrades",C(0)), *list=codes;
        const char *matches="";
        while (list && *list) {
            char *id=strsep(&list,";");
            if (!guid(id) || EQ(id,prop(s,"ProductCode"))) continue;
            const char *key=join(s,"2 " ARP "%s",id);
            char *version=reg_text(key,"DisplayVersion"), *lang=reg_text(key,"Language");
            u64 v=version_number(NZ(version),3), lo=version_number(C(1),3), hi=version_number(C(2),3);
            bool ok=version && (!*C(1)||v>lo||(v==lo&&(a&256))) && (!*C(2)||v<hi||(v==hi&&(a&512))) &&
                (!*C(3) || contains(C(3),NZ(lang)) != !!(a&1024));
            free(version); free(lang);
            if (!ok) continue;
            if (remove) {
                if (!*prop(s,C(6))) continue;
                u32 e=*C(5) && !EQ(C(5),"ALL") ? 1626 : remove_old(s,id);
                if (e) { message(s,id,e); if (!(a&4)) { free(codes); return e; } }
            } else matches=*matches?join(s,"%s;%s",matches,id):join(s,"%s",id);
        }
        free(codes);
        if (!remove) set(s,C(6),matches);
    }
    return 0;
}

static u32 action_run(Session *,const char *);
static u32 run_action(Session *,const char *);
static u32 script_call(Session *s,const char *name,const char *data,int mode) {
    const char *prev=prop(s,"CustomActionData");
    set(s,"CustomActionData",data);
    s->mode=mode;
    u32 e=action_run(s,name);
    s->mode=0;
    set(s,"CustomActionData",prev);
    return e;
}
static u32 flush_script(Session *s,bool final) {
    while (s->head) {
        Job *j=s->head;
        s->head=j->next;
        if (!s->head) s->tail=NULL;
        if (j->mode==18) {
            Undo *u=save(s,ROLLBACK_ACTION,j->name);
            if (!u) return 8;
            u->name=j->data;
        } else if (j->mode==19) {
            j->next=NULL;
            if (s->last) s->last->next=j; else s->commit=j;
            s->last=j;
        } else TRY(script_call(s,j->name,j->data,j->mode));
    }
    if (final) {
        for (Job *j=s->commit;j;j=j->next) TRY(script_call(s,j->name,j->data,19));
        s->commit=s->last=NULL;
    }
    return 0;
}
static int scheduled(Session *s,const char *name) {
    MTable *t=ms_table(s->db,"CustomAction");
    int type=atoi(cell(t,lookup(t,name),1));
    if (type&1024) return type&256?18:type&512?19:17;
    static const char *const operations[]={"InstallFiles","RemoveFiles","CreateFolders","RemoveFolders",
        "WriteRegistryValues","RemoveRegistryValues","CreateShortcuts","RemoveShortcuts","DuplicateFiles",
        "RemoveDuplicateFiles","WriteIniValues","RemoveIniValues","WriteEnvironmentStrings","RemoveEnvironmentStrings",
        "InstallServices","StartServices","StopServices","DeleteServices","PublishProduct","RegisterProduct","RegisterUser",
        "UnpublishProduct","UnregisterProduct","PublishFeatures","UnpublishFeatures","ProcessComponents",NULL};
    for (int i=0;s->active && operations[i];i++) if (EQ(name,operations[i])) return 1;
    return 0;
}
