// Lớp ghi Sequential phải xếp trường đúng thứ tự khai báo kể cả khi có trường chuỗi: mã quản lý ghim đối tượng rồi ghi theo Marshal.OffsetOf (Font.ToLogFont của System.Drawing làm vậy).
using System; using System.Runtime.InteropServices;
[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] class Log { public int h, w; public byte italic, charset; public short pad; public int last; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 8)] public string face; }
[StructLayout(LayoutKind.Sequential)] class Mix { public byte a; public int b; public byte c; public long d; public string s; }
[StructLayout(LayoutKind.Sequential)] class Son : Log { public byte x; public int y; }
class P {
    static void Set(object o, string f, byte v) { var g = GCHandle.Alloc(o, GCHandleType.Pinned); Marshal.WriteByte(g.AddrOfPinnedObject(), (int)Marshal.OffsetOf(o.GetType(), f), v); g.Free(); }
    static void Main() {
        var l = new Log { face = "abc" }; Set(l, "charset", 7); Set(l, "last", 9); Set(l, "h", 1); Console.WriteLine(l.h + " " + l.w + " " + l.italic + " " + l.charset + " " + l.pad + " " + l.last + " " + l.face);
        var m = new Mix { s = "x" }; Set(m, "a", 1); Set(m, "b", 2); Set(m, "c", 3); Set(m, "d", 4); Console.WriteLine(m.a + " " + m.b + " " + m.c + " " + m.d + " " + m.s); GC.Collect(); Console.WriteLine(m.s + l.face);
        var p = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(Log))); Marshal.StructureToPtr(l, p, false); var k = (Log)Marshal.PtrToStructure(p, typeof(Log)); Marshal.FreeHGlobal(p); Console.WriteLine(k.charset + " " + k.last + " " + k.face);
        var s = new Son { face = "con", x = 5, y = 6 }; Console.WriteLine(s.face + s.x + s.y);
    }
}
