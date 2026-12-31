// Linux host test. Compile with the same flags as nt_driver_queue28.c.
#include "../nt_driver_wdf.c"
#include <assert.h>
#include <stdio.h>
int main(void) {
    Device d = { .wdm=0x10000, .serial=1 }, other = { .wdm=0x20000, .serial=2 };
    FileObj f = { .fo=0x30000, .serial=1, .dev=&d };
    Target t = { .state=T_CLOSED };
    d.files=&f;
    d.link=&other;
    devices=&d;
    u64 p[6]={48ull | (1ull<<32), 0,0,0,other.wdm,f.fo};
    u64 reopen[6]={48ull | (3ull<<32)};
    assert(target_open(&t,(u64)p)==NOT_SUPPORTED);
    assert(t.state==T_CLOSED && !target_wdm(&t,true));
    p[4]=d.wdm;
    p[5]=1;
    assert(target_open(&t,(u64)p)==NOT_SUPPORTED);
    p[5]=f.fo;
    assert(!target_open(&t,(u64)p));
    assert(target_wdm(&t,true)==f.fo && target_wdm(&t,false)==d.wdm);
    assert(target_open(&t,(u64)p)==BAD_STATE);
    assert(!target_change(&t,T_STOPPED) && target_wdm(&t,true)==f.fo);
    assert(!target_change(&t,T_QUERY));
    assert(!target_wdm(&t,true) && !target_wdm(&t,false));
    assert(!target_open(&t,(u64)reopen) && target_wdm(&t,true)==f.fo);
    assert(!target_change(&t,T_QUERY));
    ++f.serial;
    assert(target_open(&t,(u64)reopen)==BAD_STATE);
    assert(t.state==T_CLOSED && !target_wdm(&t,true));
    assert(!target_open(&t,(u64)p));
    d.files=NULL;
    assert(!target_wdm(&t,true) && !target_wdm(&t,false));
    d.files=&f;
    assert(!target_open(&t,(u64)p));
    ++d.serial;
    assert(!target_wdm(&t,true) && t.state==T_CLOSED);
    p[5]=0;
    assert(!target_open(&t,(u64)p));
    assert(target_wdm(&t,false)==d.wdm && !target_wdm(&t,true));
    assert(!target_change(&t,T_CLOSED));
    assert(!t.serial && !t.wdm && !t.file && !t.file_serial);
    puts("R28 existing local device/file target, query/reopen, cross-device rejection and stale generation PASS");
}
