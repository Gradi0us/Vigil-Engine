import re,sys,glob,os
src=sys.argv[1]; rows=[]; seen=set()
for f in sorted(glob.glob(src+"/nt_them_cuaso2_*.c")):
    T=open(f).read(); T=re.sub(r"\b(?:TODEC|FROMDEC|FROMDISP)\((Var\w+),", r"\nW(oleaut32, \1) (", T); T=re.sub(r"\bWIRE\((\w+), (\w+)\)", lambda m: "".join("\nW(%s, %s_User%s)"%(m[1],m[2],x) for x in ("Size","Marshal","Unmarshal","Free")), T) if "#define WIRE" in T else T
    for m in re.finditer(r"^(?:W|FWD|VAL|ERR)\((\w+), ?(\w+)[,)]", T, re.M):
        if m[2]=='name': continue
        if m[1] in ('d','dll'): continue
        k=(m[1],m[2])
        if k in seen: print("trùng",k); continue
        seen.add(k); rows.append(k)
o=['// Bảng hàm của các tệp nt_them_cuaso2_*.c: cửa sổ, vỏ, COM, vòng sáu. Đứng sau mọi bảng chính, nên chỉ có hiệu lực với tên chưa ai viết.','#include "nt.h"','','#define LIST(X) \\']
line='   '
for d,n in rows:
    t=f' X({d}, {n})'
    if len(line)+len(t)>180: o.append(line+' \\'); line='   '
    line+=t
o.append(line); o+=['#define DECL(dll, name) u64 c2_##dll##_##name(Cpu *);','LIST(DECL)','#define ROW(dll, name) { #dll, #name, c2_##dll##_##name, NULL },','extern const Api api_cuaso2[];','const Api api_cuaso2[] = { LIST(ROW) { 0 } };','']
open(src+"/nt_them_cuaso2.c","w").write("\n".join(o)); print(len(rows),"hàm")
