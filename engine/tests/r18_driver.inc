// Chạy trong driver mẫu với cả hai kiểu bảng hàm KMDF.
static ULONG late_children, parent_cleanups, child_destroys;
static VOID NTAPI test_parent_cleanup(H parent) {
    ATTR a = attr(NULL, parent);
    H late = NULL;
    parent_cleanups++;
    if (NT_SUCCESS(S(ObjCreate, &a, &late))) {
        late_children++;
        V(ObjDelete, late);
    }
}
static VOID NTAPI test_child_destroy(H child) { (void)child; child_destroys++; }
static void test_r18_driver(void) {
    ATTR parent_attr = attr(NULL, device);
    H parent = NULL, child = NULL;
    parent_attr.Cleanup = test_parent_cleanup;
    late_children = parent_cleanups = child_destroys = 0;
    T(NT_SUCCESS(S(ObjCreate, &parent_attr, &parent)));
    if (parent) {
        ATTR child_attr = attr(NULL, parent);
        child_attr.Destroy = test_child_destroy;
        T(NT_SUCCESS(S(ObjCreate, &child_attr, &child)));
        if (child) V(ObjRef, child, NULL, 0, NULL);
        V(ObjDelete, parent);
        T(parent_cleanups == 1 && late_children == 0 && child_destroys == 0);
        if (child) V(ObjDeref, child, NULL, 0, NULL);
        T(child_destroys == 1);
    }
    PKTHREAD thread = KeGetCurrentThread();
    KPRIORITY old = KeSetPriorityThread(thread, 10);
    KPRIORITY previous = KeSetPriorityThread(thread, old);
    T(previous == 10);
    H mem = NULL;
    UCHAR a[4] = {1,2,3,4}, b[2] = {0};
    T(NT_SUCCESS(S(MemPre, NULL, a, sizeof a, &mem)));
    if (!mem) return;
    T(S(MemAssign, mem, NULL, sizeof a) == STATUS_INVALID_PARAMETER);
    T(S(MemAssign, mem, b, (SIZE_T)0) == STATUS_INVALID_PARAMETER);
    T(S(MemOut, mem, (SIZE_T)0, NULL, sizeof b) == STATUS_INVALID_PARAMETER);
    T(S(MemIn, mem, (SIZE_T)-1, b, sizeof b) == (NTSTATUS)0xC0000206);
    T(S(MemOut, mem, (SIZE_T)3, b, sizeof b) == STATUS_BUFFER_TOO_SMALL);
    T(NT_SUCCESS(S(MemOut, mem, (SIZE_T)2, b, sizeof b)) && b[0]==3 && b[1]==4);
    T(NT_SUCCESS(S(MemAssign, mem, b, sizeof b)));
    T(NT_SUCCESS(S(MemIn, mem, (SIZE_T)0, a, sizeof b)) && b[0]==1 && b[1]==2);
    V(ObjDelete, mem);
}
