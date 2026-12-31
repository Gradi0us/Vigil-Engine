// FormatterServices.GetUninitializedObject: không chạy hàm tạo, Nullable<T> cho ra T, và loại ngoại lệ với kiểu không tạo được (.NET Framework).
using System; using System.Collections.Generic; using System.Runtime.Serialization;
class A { public int X = 5; public A() { X = 6; } } abstract class B { } interface I { } class G<T> { public T V; }
class P {
    static void Try(Type t) { try { var o = FormatterServices.GetUninitializedObject(t); Console.WriteLine(t + " -> " + o.GetType() + " " + o); } catch (Exception e) { Console.WriteLine(t + ": " + e.GetType().FullName); } }
    static void Main() {
        Console.WriteLine(((A)FormatterServices.GetUninitializedObject(typeof(A))).X); Try(typeof(int?)); Try(typeof(Guid)); Try(typeof(G<int>));
        foreach (var t in new[] { typeof(B), typeof(I), typeof(Array), typeof(string), typeof(int[]), typeof(int[,]), typeof(int).MakePointerType(), typeof(int).MakeByRefType(), typeof(G<>), typeof(G<>).GetGenericArguments()[0] }) Try(t);
        try { Activator.CreateInstance(typeof(B)); } catch (Exception e) { Console.WriteLine(e.GetType().Name); } Console.WriteLine(Activator.CreateInstance(typeof(int?)) == null);
    }
}
