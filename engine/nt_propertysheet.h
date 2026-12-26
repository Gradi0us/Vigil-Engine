// Trang giữ bản sao PROPSHEETPAGE cho tới PSPCB_RELEASE.
typedef struct SheetPage {
    struct SheetPage *next;
    bool wide;
    u32 wnd;
    u64 data[];
} SheetPage;
static SheetPage *sheet_pages;
static u64 sheet_callback(SheetPage *p,u32 parent,u32 code) {
    if (!(p->data[0]>>32&128) || !p->data[7]) return 1;
    return guest_call(&self->cpu,p->data[7],3,(u64[]){parent,code,(u64)p->data});
}
static SheetPage *sheet_copy(const void *src,bool wide) {
    if (!src) return NULL;
    u32 n=r32(src);
    if (n<64 || n>4096) return NULL;
    SheetPage *p=calloc(1,sizeof *p+MAX(104u,n));
    if (!p) return NULL;
    memcpy(p->data,src,n); p->wide=wide;
    if (p->data[0]>>32&64 && p->data[8]) ++*(u32 *)p->data[8];
    sheet_callback(p,0,0);
    return p;
}
static void sheet_free(SheetPage *p) {
    if (!p) return;
    sheet_callback(p,0,1);
    if (p->data[0]>>32&64 && p->data[8]) --*(u32 *)p->data[8];
    free(p);
}
static u64 sheet_create(Cpu *c,bool wide) {
    SheetPage *p=sheet_copy(P(void,0),wide);
    if (!p) { set_err(c,87); return 0; }
    gui_lock(); p->next=sheet_pages; sheet_pages=p; gui_unlock();
    return (u64)p;
}
static SheetPage *sheet_take(u64 id) {
    gui_lock();
    SheetPage **link=&sheet_pages;
    while (*link && (u64)*link!=id) link=&(*link)->next;
    SheetPage *p=*link;
    if (p) *link=p->next;
    gui_unlock();
    return p;
}
API(comctl32_CreatePropertySheetPageA) { return sheet_create(c,false); }
API(comctl32_CreatePropertySheetPageW) { return sheet_create(c,true); }
API(c2_comctl32_DestroyPropertySheetPage) {
    SheetPage *p=sheet_take(arg(c,0));
    if (!p) { set_err(c,6); return 0; }
    sheet_free(p); return 1;
}
typedef struct {
    u32 count,h,back,next,finish,heading,buttons;
    int active;
    bool wizard,busy;
    SheetPage *pages[100];
} SheetState;
static i64 sheet_notify(SheetState *s,int i,int code,u64 value) {
    struct { u64 from,id; int code,pad; u64 param; } note={s->h,0,code,0,value};
    return (i64)send(s->pages[i]->wnd,0x4e,0,(u64)&note);
}
static void sheet_buttons(SheetState *s,u32 mask) {
    s->buttons=mask;
    enable_window(s->back,mask&1);
    enable_window(s->next,(mask&2)!=0);
    show_window(s->next,(mask&12)?0:8);
    show_window(s->finish,(mask&12)?8:0);
    enable_window(s->finish,(mask&4)!=0);
}
static int sheet_index(SheetState *s,u64 id) {
    for (u32 i=0;i<s->count;i++) if (s->pages[i]->data[2]==id || (u64)s->pages[i]==id) return (int)i;
    return -1;
}
static u16 *sheet_text(u64 ptr,bool wide) {
    if (ptr<=65535) return NULL;
    return wide?wdup((u16 *)ptr):a2wdup((char *)ptr);
}
static bool sheet_field(const u8 *p,u32 n,u64 *at,bool ordinal) {
    if (ordinal && *at+4<=n && r16(p+*at)==65535) { *at+=4; return true; }
    while (*at+2<=n) {
        *at+=2;
        if (!r16(p+*at-2)) return true;
    }
    return false;
}
// Kiểm hết tài nguyên trước khi giao cho dlg_create.
static bool sheet_template(const u8 *p,u32 n) {
    if (n<24) return false;
    bool ex=r16(p)==1 && r16(p+2)==65535;
    u64 at=ex?26:18;
    u32 count=r16(p+(ex?16:8)),style=r32(p+(ex?12:0));
    if (!sheet_field(p,n,&at,true) || !sheet_field(p,n,&at,true) || !sheet_field(p,n,&at,false)) return false;
    if (style&64) {
        at+=ex?6:2;
        if (!sheet_field(p,n,&at,false)) return false;
    }
    for (u32 j=0;j<count;j++) {
        at=((at+3)&~3ull)+(ex?24:18);
        if (!sheet_field(p,n,&at,true) || !sheet_field(p,n,&at,true) || at+2>n) return false;
        u32 extra=r16(p+at);
        at+=ex?2+extra:MAX(2u,extra);
        if (at>n) return false;
    }
    return true;
}
static bool sheet_select(SheetState *s,int i) {
    int old=s->active;
    if (i==old) return old>=0;
    if (i<0 || i>=(int)s->count || (old>=0 && sheet_notify(s,old,-201,0))) return false;
    for (u32 tries=0;tries<s->count && i>=0 && i<(int)s->count;tries++) {
        SheetPage *p=s->pages[i];
        u64 *a=p->data;
        u32 flags=a[0]>>32;
        if (s->wizard) sheet_buttons(s,(i?1:0)|(i+1==(int)s->count?4:2));
        if (!p->wnd) {
            if (!sheet_callback(p,s->h,2)) break;
            u32 n=0,err=0;
            const u8 *t=flags&1?(const u8 *)a[2]:gui_resource(a[1],5,a[2],p->wide,&n);
            if (!t || (!(flags&1) && !sheet_template(t,n))) break;
            p->wnd=dlg_create(a[1],t,s->h,a[5],(u64)a,p->wide,false,&err);
            if (!p->wnd) break;
            set_pos(p->wnd,0,12,44,496,288,NOACTIVATE);
        }
        i64 r=sheet_notify(s,i,-200,0);
        if (r==-1) { i+=i<old?-1:1; continue; }
        if (r) { i=sheet_index(s,r); continue; }
        if (old>=0 && old!=i) show_window(s->pages[old]->wnd,0);
        s->active=i;
        if (s->wizard) {
            u16 *title=sheet_text(flags&0x1000?a[9]:flags&8?a[4]:0,p->wide);
            send(s->heading,WM_SETTEXT,0,(u64)(title?title:u"")); free(title);
        }
        show_window(p->wnd,8);
        return true;
    }
    return false;
}
static u64 sheet_proc(u32 h,u32 msg,u64 wp,u64 lp) {
    Dlg *dlg=dlg_of(h);
    SheetState *s=dlg?dlg->data:NULL;
    if (!s) return 0;
    if (msg==0x470 && s->wizard) { sheet_buttons(s,(u32)lp); return 1; }
    if (msg==0x476) return s->active>=0?s->pages[s->active]->wnd:0;
    if (s->busy || s->active<0) return 0;
    int id=(int)(wp&65535);
    if (msg==WM_CLOSE) id=2;
    else if (msg==0x471) {
        static const int map[]={0x3023,0x3024,0x3025,1,0x3021,2};
        if (wp>=6) return 0;
        id=map[wp];
    } else if (msg==0x46e) id=0x3021;
    else if (msg==0x465 || msg==0x472) {
        int target=lp?sheet_index(s,lp):(int)wp;
        s->busy=true; bool ok=sheet_select(s,target); s->busy=false; return ok;
    } else if (msg!=WM_COMMAND || (wp>>16)) return 0;
    int i=s->active;
    s->busy=true;
    if (id==2) {
        if (!sheet_notify(s,i,-209,0)) {
            for (u32 j=0;j<s->count;j++) if (s->pages[j]->wnd) sheet_notify(s,j,-203,1);
            dlg_end(h,0);
        }
    } else if (id>=100 && id<200) sheet_select(s,id-100);
    else if (s->wizard) {
        if (id==1) id=s->buttons&12?0x3025:0x3024;
        if (id==0x3025 && (s->buttons&4)) {
            if (!sheet_notify(s,i,-208,0)) dlg_end(h,1);
        } else if ((id==0x3023 && (s->buttons&1)) || (id==0x3024 && (s->buttons&2))) {
            bool back=id==0x3023;
            i64 r=sheet_notify(s,i,back?-206:-207,0);
            if (r!=-1) sheet_select(s,r?sheet_index(s,r):i+(back?-1:1));
        }
    } else if ((id==1 || id==0x3021) && !sheet_notify(s,i,-201,0)) {
        for (u32 j=0;j<s->count;j++) if (s->pages[j]->wnd && sheet_notify(s,j,-202,id==1)) {
            s->busy=false; return 0;
        }
        if (id==1) dlg_end(h,1);
    }
    s->busy=false;
    return 1;
}
static u64 sheet_run(Cpu *c,bool wide) {
    const u64 *a=P(u64,0);
    if (!a || (u32)a[0]<72 || !a[7] || !(u32)a[5] || (u32)a[5]>100) {
        set_err(c,87); return ~0ull;
    }
    u32 flags=a[0]>>32;
    if (flags&0x400) { log_api("PropertySheet: PSH_MODELESS"); set_err(c,120); return ~0ull; }
    SheetState s={.count=(u32)a[5],.active=-1,.wizard=(flags&0x01406020)!=0};
    u64 result=~0ull;
    const u8 *src=(const u8 *)a[7];
    for (u32 i=0;i<s.count;i++) {
        SheetPage *p=s.pages[i]=flags&8?sheet_copy(src,wide):sheet_take(((u64 *)src)[i]);
        if (!p) { set_err(c,87); goto done; }
        if (flags&8) src+=(u32)p->data[0];
    }
    u16 *caption=sheet_text(a[4],wide);
    u32 h=s.h=own_dialog(a[1],caption?caption:u"",520,388,WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,sheet_proc,&s);
    free(caption);
    if (!h) goto done;
    u64 font=gdi_stock(17);
    if (s.wizard) {
        s.heading=own_control(h,"STATIC",u"",0,0,(Rect){16,12,504,40},0,font);
        s.back=own_control(h,"BUTTON",u"< Back",WS_TABSTOP,0,(Rect){220,346,310,376},0x3023,font);
        s.next=own_control(h,"BUTTON",u"Next >",WS_TABSTOP|1,0,(Rect){316,346,406,376},0x3024,font);
        s.finish=own_control(h,"BUTTON",u"Finish",WS_TABSTOP|1,0,(Rect){316,346,406,376},0x3025,font);
    } else {
        int w=496/(int)s.count;
        for (u32 i=0;i<s.count;i++) {
            SheetPage *p=s.pages[i];
            u16 *label=sheet_text(p->data[0]>>32&8?p->data[4]:0,p->wide);
            int x=12+w*(int)i;
            own_control(h,"BUTTON",label?label:u"Page",WS_TABSTOP,0,(Rect){x,8,x+w,36},100+i,font);
            free(label);
        }
        own_control(h,"BUTTON",u"OK",WS_TABSTOP|1,0,(Rect){220,346,310,376},1,font);
        if (!(flags&128)) own_control(h,"BUTTON",u"Apply",WS_TABSTOP,0,(Rect){316,346,406,376},0x3021,font);
    }
    own_control(h,"BUTTON",u"Cancel",WS_TABSTOP,0,(Rect){412,346,502,376},2,font);
    int first=flags&64?0:(int)a[6];
    if (!sheet_select(&s,first>=0 && first<(int)s.count?first:0)) { destroy_window(h); goto done; }
    if ((flags&256) && a[8]) guest_call(c,a[8],3,(u64[]){h,1,0});
    result=own_run(h,a[1]);
done:
    for (u32 i=0;i<s.count;i++) sheet_free(s.pages[i]);
    return result;
}
API(comctl32_PropertySheetA) { return sheet_run(c,false); }
API(comctl32_PropertySheetW) { return sheet_run(c,true); }
