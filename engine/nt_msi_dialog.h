static u32 show_dialog(Session *s,const char *name,int depth) {
    Cpu *c=s->cpu;
    MTable *d=ms_table(s->db,"Dialog"), *ct=ms_table(s->db,"Control");
    if (depth>12 || !ct || ct->rows>65534) return 1626;
    u64 *windows=calloc(ct->rows+1,sizeof(u64));
    if (!windows) return 8;
    u32 result=0;
    for (int pass=0;pass<512;pass++) {
        int row=lookup(d,name);
        if (row<0) { result=1626; break; }
        const char *next=NULL;
        u64 win=USER("CreateWindowExA",0,(u64)"STATIC",(u64)format(s,cell(d,row,6),NULL),0x10ca0000,
            120,100,2*atoi(cell(d,row,3))+16,2*atoi(cell(d,row,4))+40,0,0,0,0);
        if (!win) { result=1603; break; }
        MTable *t=ct;
        ROWS(t,i) {
            windows[i]=0;
            if (!EQ(C(0),name)) continue;
            bool edit=EQ(C(2),"Edit")||EQ(C(2),"PathEdit"), check=EQ(C(2),"CheckBox");
            const char *cls=edit?"EDIT":check||EQ(C(2),"PushButton")?"BUTTON":
                EQ(C(2),"ProgressBar")?"msctls_progress32":"STATIC";
            int flags=atoi(C(7));
            const char *text=edit?prop(s,C(8)):format(s,C(9),NULL);
            u32 style=0x40000000|((flags&1)?0x10000000:0)|((flags&2)?0:0x08000000)|
                (edit?0x800080:check?3:0);
            windows[i]=USER("CreateWindowExA",0,(u64)cls,(u64)text,style,2*atoi(C(3)),2*atoi(C(4)),
                2*atoi(C(5)),2*atoi(C(6)),win,i+10,0,0);
            if (!windows[i]) result=1603;
            if (check && *prop(s,C(8))) USER("SendMessageA",windows[i],241,1,0);
            if (EQ(C(1),cell(d,row,7))) USER("SetFocus",windows[i]);
        }
        bool done=false;
        USER("UpdateWindow",win);
        while (!result && !done && USER("IsWindow",win)) {
            u64 m[8]={0};
            if ((int)USER("GetMessageW",(u64)m,0,0,0)<=0) { result=1602; break; }
            const char *clicked=NULL;
            u32 msg=m[1];
            if (msg==16 && m[0]==win) { result=1602; break; }
            if (msg==256 && (m[2]==13 || m[2]==27)) clicked=cell(d,row,m[2]==13?8:9);
            ROWS(t,i) if (windows[i] && ((msg==514 && m[0]==windows[i]) ||
                (msg==273 && m[0]==win && m[3]==windows[i] && !(m[2]>>16)))) clicked=C(1);
            USER("TranslateMessage",(u64)m);
            USER("DispatchMessageW",(u64)m);
            if (!clicked) continue;
            ROWS(t,i) if (windows[i] && *C(8)) {
                if (EQ(C(2),"Edit") || EQ(C(2),"PathEdit")) {
                    char buf[4096]={0};
                    USER("GetWindowTextA",windows[i],(u64)buf,sizeof buf);
                    set(s,C(8),buf);
                } else if (EQ(C(2),"CheckBox")) {
                    MTable *checks=ms_table(s->db,"CheckBox");
                    const char *v=cell(checks,lookup(checks,C(8)),1);
                    set(s,C(8),USER("SendMessageA",windows[i],240,0,0)?(*v?v:"1"):"");
                }
            }
            MTable *events=ms_table(s->db,"ControlEvent");
            int order=-1;
            while (events && !result) {
                int best=INT_MAX;
                for (int i=0;i<events->rows;i++) {
                    int n=atoi(cell(events,i,5));
                    if (n>order && n<best && EQ(cell(events,i,0),name) && EQ(cell(events,i,1),clicked)) best=n;
                }
                if (best==INT_MAX) break;
                order=best;
                MTable *t=events;
                ROWS(t,i) if (EQ(C(0),name)&&EQ(C(1),clicked)&&atoi(C(5))==order) {
                    int test=ms_condition(C(4),resolve,s);
                    if (!test) continue;
                    if (test==3) { result=1603; break; }
                    const char *event=C(2), *v=format(s,C(3),NULL);
                    size_t n=strlen(event);
                    if (n>2 && *event=='[' && event[n-1]==']') set(s,join(s,"%.*s",(int)n-2,event+1),EQ(v,"{}")?"":v);
                    else if (EQ(event,"NewDialog")) { next=v; done=true; }
                    else if (EQ(event,"SpawnDialog")) result=show_dialog(s,v,depth+1);
                    else if (EQ(event,"DoAction")) result=run_action(s,v);
                    else if (EQ(event,"EndDialog")) {
                        done=true;
                        result=EQ(v,"Exit")?1602:EQ(v,"Error")?1603:0;
                    } else { message(s,event,1626); result=1626; }
                    if (result) break;
                }
            }
        }
        USER("DestroyWindow",win);
        if (!done && !result) result=1602;
        if (result || !next) break;
        name=next;
        if (pass==511) result=1603;
    }
    free(windows);
    return result;
}
