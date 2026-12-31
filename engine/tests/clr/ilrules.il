// Luật mà trình dịch C# không cho viết sai: quyền truy cập, kiểu hỏng, hiệp biến hai lượt, gọi đuôi qua con trỏ hàm. Đáp án theo .NET trên Windows, ghi sẵn trong ilrules.want.
.assembly extern mscorlib { .ver 4:0:0:0 .publickeytoken = (B7 7A 5C 56 19 34 E0 89) }
.assembly ilrules { }

.class public Hidden extends [mscorlib]System.Object {
  .field private static int32 secret
  .method private static void Priv(int32 x) { ret }
  .method family static void Fam() { ret }
  .method assembly static void Asm() { ldstr "asm ok" call void [mscorlib]System.Console::WriteLine(string) ret }
  .class nested public Inside extends [mscorlib]System.Object {
    .method public static void Go() { ldc.i4.1 call void Hidden::Priv(int32) ldc.i4.2 stsfld int32 Hidden::secret call void Hidden::Fam() ldstr "nested ok" call void [mscorlib]System.Console::WriteLine(string) ret }
  }
}
.class public Child extends Hidden { .method public static void Go() { call void Hidden::Fam() call void Hidden::Asm() ldstr "family ok" call void [mscorlib]System.Console::WriteLine(string) ret } }

.class interface abstract INeed { .method public abstract virtual instance void A() { } .method public abstract virtual instance void B() { } }
.class public NoImpl`1<T> extends [mscorlib]System.Object implements INeed {
  .method public specialname rtspecialname instance void .ctor() { ldarg.0 call instance void [mscorlib]System.Object::.ctor() ret }
  .method public virtual final newslot instance void A() { ret }
}
.class public Box`1<T> extends [mscorlib]System.Object { .method public specialname rtspecialname instance void .ctor() { ldarg.0 call instance void [mscorlib]System.Object::.ctor() ret } }
.class public sequential sealed SyncVal extends [mscorlib]System.ValueType { .field public int32 x .method public instance int32 F() cil managed synchronized { ldc.i4.4 ret } }
.class public explicit sealed Crooked extends [mscorlib]System.ValueType { .field [0] public int16 a .field [2] public object o }
.class interface abstract IIn<-T> { .method public abstract virtual instance string Who() { } }
.class public Two extends [mscorlib]System.Object implements class IIn<class Hidden>, class IIn<class Child> {
  .method public specialname rtspecialname instance void .ctor() { ldarg.0 call instance void [mscorlib]System.Object::.ctor() ret }
  .method public virtual final newslot instance string mH() { .override method instance string class IIn<class Hidden>::Who() ldstr "Hidden" ret }
  .method public virtual final newslot instance string mC() { .override method instance string class IIn<class Child>::Who() ldstr "Child" ret }
}
.class public GrandChild extends Child { }

.class public Program extends [mscorlib]System.Object {
  .method static void T1() cil managed noinlining { ldstr "before" call void [mscorlib]System.Console::WriteLine(string) ldc.i4.1 call void Hidden::Priv(int32) ret }
  .method static void T2() cil managed noinlining { ldsfld int32 Hidden::secret pop ret }
  .method static void T3() cil managed noinlining { ldnull ldftn void Hidden::Fam() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) pop ret }
  .method static void T4() cil managed noinlining { newobj instance void class NoImpl`1<string>::.ctor() pop ret }
  .method static void T5() cil managed noinlining { newobj instance void class Box`1<void>::.ctor() pop ret }
  .method static void T6() cil managed noinlining { .locals init (valuetype SyncVal v) ldloca.s v call instance int32 SyncVal::F() pop ret }
  .method static void T7() cil managed noinlining { .locals init (valuetype Crooked v) ldloca.s v initobj Crooked ret }
  .method static void Try(class [mscorlib]System.Threading.ThreadStart f) {
    .try { ldarg.0 callvirt instance void [mscorlib]System.Threading.ThreadStart::Invoke() ldstr "no error" call void [mscorlib]System.Console::WriteLine(string) leave done }
    catch [mscorlib]System.MemberAccessException { callvirt instance string [mscorlib]System.Exception::get_Message() call void [mscorlib]System.Console::WriteLine(string) leave done }
    catch [mscorlib]System.TypeLoadException { callvirt instance class [mscorlib]System.Type [mscorlib]System.Exception::GetType() call void [mscorlib]System.Console::WriteLine(object) leave done }
    done: ret
  }
  .method static int32 Down(int32 n, int64 sum) cil managed noinlining {
    ldarg.0 brtrue again ldarg.1 call void [mscorlib]System.Console::WriteLine(int64) ldc.i4.7 ret
    again: ldarg.0 ldc.i4.1 sub ldarg.1 ldarg.0 conv.i8 add ldftn int32 Program::Down(int32, int64) tail. calli int32(int32, int64) ret
  }
  .method static int32 Main() {
    .entrypoint
    call void Hidden/Inside::Go() call void Child::Go()
    ldnull ldftn void Program::T1() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T2() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T3() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T4() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T4() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T5() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T6() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    ldnull ldftn void Program::T7() newobj instance void [mscorlib]System.Threading.ThreadStart::.ctor(object, native int) call void Program::Try(class [mscorlib]System.Threading.ThreadStart)
    newobj instance void Two::.ctor() dup dup
    callvirt instance string class IIn<class Child>::Who() call void [mscorlib]System.Console::WriteLine(string)
    callvirt instance string class IIn<class GrandChild>::Who() call void [mscorlib]System.Console::WriteLine(string)
    castclass class IIn<class Hidden> callvirt instance string class IIn<class Hidden>::Who() call void [mscorlib]System.Console::WriteLine(string)
    ldc.i4 1000000 ldc.i4.0 conv.i8 call int32 Program::Down(int32, int64) ret
  }
}
