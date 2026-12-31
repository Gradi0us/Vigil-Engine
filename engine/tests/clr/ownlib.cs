// lib:Mono.Cecil
// Chương trình mang theo Mono.Cecil.dll riêng (AssetStudio, ILSpy...): phải dùng đúng bản đó, không lấy bản của Mono thế vào.
using System;
class P {
    static void Main() {
        Console.WriteLine(new Mono.Cecil.Rieng().Ten());
        Console.WriteLine(typeof(Mono.Cecil.Rieng).Assembly.GetName().Version);
        Console.WriteLine(System.Reflection.Assembly.Load("Mono.Cecil") == typeof(Mono.Cecil.Rieng).Assembly);
    }
}
