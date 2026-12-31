// Ngoại lệ ném giữa hàm tạo: biến nhận kết quả phải giữ giá trị cũ, kể cả với lớp MarshalByRefObject khi remoting bật.
using System;
class X : MarshalByRefObject { public int v; public X(bool t){ v=1; if(t) throw new InvalidOperationException("x"); v=2; } }
struct S { public int a,b; public S(bool t){ a=5; b=0; if(t) throw new InvalidOperationException("s"); b=6; } }
class P { X fld; static X st;
 static void Main(){ AppDomain.CreateDomain("phu"); X x=null; int n=0; do { try { x=new X(n++<2); } catch(InvalidOperationException){ Console.WriteLine("bat "+(x==null)); } } while(x==null); Console.WriteLine(n+" "+x.v);
  X y=x; try{ y=new X(true);}catch{} Console.WriteLine(ReferenceEquals(x,y));
  S s=new S(false); try{ s=new S(true);}catch{} Console.WriteLine(s.a+" "+s.b); S s2=default(S); try{ s2=new S(true);}catch{} Console.WriteLine(s2.a+" "+s2.b);
  var p=new P(); try{ p.fld=new X(true);}catch{} Console.WriteLine(p.fld==null); try{ st=new X(true);}catch{} Console.WriteLine(st==null);
  var a=new X[1]; try{ a[0]=new X(true);}catch{} Console.WriteLine(a[0]==null); string q="g"; try{ q=new string('a',-1);}catch(ArgumentException){} Console.WriteLine(q);
  int k=7; try{ k=F(true);}catch{} Console.WriteLine(k); S s3=new S(false); try{ s3=G(true);}catch{} Console.WriteLine(s3.b); }
 static int F(bool t){ if(t) throw new InvalidOperationException(); return 1; } static S G(bool t){ S r=new S(); r.b=99; if(t) throw new InvalidOperationException(); return r; } }
