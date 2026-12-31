#include <windows.h>
#include <aclapi.h>
#include <stdio.h>

static int probe(int wide) {
    EXPLICIT_ACCESS_W entries[3] = {0};
    BYTE sid[3][SECURITY_MAX_SID_SIZE];
    WELL_KNOWN_SID_TYPE types[] = {WinLocalSystemSid, WinBuiltinAdministratorsSid, WinBuiltinUsersSid};
    PACL acl = NULL;
    for (int i = 0; i < 3; ++i) {
        DWORD size = sizeof sid[i];
        if (!CreateWellKnownSid(types[i], NULL, sid[i], &size)) return 1;
        entries[i].grfAccessPermissions = 1u << i;
        entries[i].grfAccessMode = GRANT_ACCESS;
        entries[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[i].Trustee.ptstrName = (LPWSTR)sid[i];
    }
    DWORD err = wide ? SetEntriesInAclW(3, entries, NULL, &acl)
                     : SetEntriesInAclA(3, (EXPLICIT_ACCESS_A *)entries, NULL, &acl);
    unsigned seen = 0;
    if (!err && acl && acl->AceCount == 3) {
        for (DWORD i = 0; i < 3; ++i) {
            ACCESS_ALLOWED_ACE *ace;
            if (!GetAce(acl, i, (void **)&ace) || ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) break;
            for (int j = 0; j < 3; ++j)
                if (ace->Mask == (1u << j) && EqualSid(&ace->SidStart, sid[j])) seen |= 1u << j;
        }
    }
    printf("SetEntriesInAcl%c error=%lu seen=%u\n", wide ? 'W' : 'A', err, seen);
    if (acl) LocalFree(acl);
    return seen != 7;
}

int main(void) {
    int result = probe(1);
    return result | probe(0);
}
