/* Process-local SCM for driver registration tests. No host driver loading.
 * Caller holds drv_lock for the entire operation. */
static pthread_mutex_t drv_lock = PTHREAD_MUTEX_INITIALIZER;
typedef struct {
    char name[257];
    u32 type, refs;
    bool deleting;
} DrvRecord;
static DrvRecord drv_records[32];
static struct { DrvRecord *record; u32 id, access; } drv_handles[128];
static u32 drv_next = 0x60000000;

static u32 drv_open(const char *name, u32 type, u32 access, u32 *out) {
    if (!name || !*name || strlen(name)>256 || strpbrk(name,"/\\")) return 123;
    DrvRecord *record=NULL, *empty=NULL;
    for (unsigned i=0;i<32;i++) {
        DrvRecord *r=&drv_records[i];
        if (!r->type) empty=r;
        else if (!strcasecmp(name,r->name)) record=r;
    }
    if (record && record->deleting) return 1072;
    if (record && type) return 1073;
    if (!record && !type) return 1060;
    if ((!record && !empty) || drv_next==0x6fffffff) return 8;
    unsigned i=0;
    while (i<128 && drv_handles[i].record) i++;
    if (i==128) return 4;
    if (!record) {
        record=empty;
        strcpy(record->name,name);
        record->type=type;
    }
    if (access & 0x10000000u) access |= 0xf01ff;
    if (access & 0x80000000u) access |= 4;
    if (access & 0x20000000u) access |= 16;
    record->refs++;
    drv_handles[i].record=record;
    drv_handles[i].id=++drv_next;
    drv_handles[i].access=access;
    *out=drv_next;
    return 0;
}

enum DrvOp { DRV_CLOSE, DRV_DELETE, DRV_QUERY, DRV_QUERY_EX, DRV_START };
static u32 drv_call(u64 id, enum DrvOp op, void *buf, u32 len, u32 *needed) {
    unsigned i=0;
    while (i<128 && drv_handles[i].id!=id) i++;
    if (i==128 || !drv_handles[i].record) return 6;
    DrvRecord *r=drv_handles[i].record;
    u32 rights=drv_handles[i].access;
    if (op==DRV_CLOSE) {
        drv_handles[i].record=NULL;
        if (!--r->refs && r->deleting) memset(r,0,sizeof *r);
        return 0;
    }
    if (op==DRV_DELETE) {
        if (!(rights & 0x10000)) return 5;
        if (r->deleting) return 1072;
        r->deleting=true;
        return 0;
    }
    if (op==DRV_START) {
        if (!(rights & 16)) return 5;
        return r->deleting ? 1072 : 50; /* ERROR_NOT_SUPPORTED */
    }
    if (!(rights & 4)) return 5;
    u32 status[9]={r->type,1}; /* SERVICE_STOPPED */
    u32 bytes=op==DRV_QUERY_EX ? 36 : 28;
    if (op==DRV_QUERY_EX && !needed) return 87;
    if (len<bytes) { if (needed) *needed=bytes; return 122; }
    if (!buf) return 87;
    memcpy(buf,status,bytes);
    return 0;
}
