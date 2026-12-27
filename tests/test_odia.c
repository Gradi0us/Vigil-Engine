#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "../engine/nt_odia_budget.h"

enum { CHUNK = 2 << 20 };

static void limits(void) {
    for (unsigned page = 4096; page <= 16384; page *= 4) {
        uint64_t blocks = (DISK_RESERVE + CHUNK) / page;
        assert(odia_room(blocks, page, CHUNK));
        assert(!odia_room(blocks - 1, page, CHUNK));
        assert(!odia_room(blocks, page, CHUNK + 1));
    }
    assert(!odia_room(UINT64_MAX, 0, CHUNK));
    assert(!odia_room(UINT64_MAX, 4096, UINT64_MAX));
    DiskMinute m[61] = {0};
    assert(odia_charge(m, 120, CHUNK));
    assert(!odia_charge(m, 119, CHUNK));
    assert(odia_charge(m, 180, DISK_HOUR - CHUNK));
    assert(!odia_charge(m, 180, 1));
    assert(odia_charge(m, 181, CHUNK));
    assert(!odia_charge(m, 181, CHUNK));
    assert(odia_charge(m, 242, DISK_HOUR));
    m[0] = (DiskMinute){242, 1}; // Wrong slot
    assert(!odia_charge(m, 243, 1));
}

static void shared_ledger(void) {
    char path[]="/tmp/vigil-odia-XXXXXX";
    int fd=mkstemp(path), other=open(path,O_RDWR);
    FILE *file=tmpfile();
    assert(fd>=0 && other>=0 && file);
    assert(!unlink(path));
    int data=fileno(file);
    assert(!flock(fd, LOCK_EX));
    assert(odia_write(other,data,"X",1,0)==ODIA_BUSY);
    assert(!flock(fd,LOCK_UN));
    assert(write(fd,"bad",3)==3);
    assert(odia_write(other,data,"X",1,0)==ODIA_BLOCKED);
    assert(lseek(data,0,SEEK_END)==0);
    assert(!ftruncate(fd,0));
    // Exactly one byte remains, shared across separate open descriptions.
    uint64_t now=(uint64_t)time(NULL)/60;
    DiskMinute m[61]={0};
    assert(odia_charge(m,now,DISK_HOUR-1));
    assert(pwrite(fd,m,sizeof m,0)==(ssize_t)sizeof m);
    pid_t child=fork();
    assert(child>=0);
    if (!child) _exit(odia_write(other,data,"A",1,0)==ODIA_WRITTEN ? 0:1);
    int status;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    assert(odia_write(fd,data,"B",1,0)==ODIA_BLOCKED);
    char result;
    assert(pread(data,&result,1,0)==1 && result=='A');
    close(fd); close(other); fclose(file);
}

int main(void) {
    limits();
    shared_ledger();
    puts("mem.odia: reserve, hour boundary, rollback, short ledger, contention and cross-process budget OK");
}
