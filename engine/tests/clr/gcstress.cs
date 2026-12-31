// Nhiều luồng cùng cấp phát trong lúc luồng khác liên tục gọi GC: không ô nhớ nào được giao hai lần, không đối tượng sống nào bị thu.
using System;
using System.Collections.Generic;
using System.Threading;

class Node { public Node Next; public int Id, Check; public byte[] Data; }

class Program {
    static volatile bool stop; static int bad;
    static void Work(object o) {
        int seed = (int)o; var keep = new Node[256];
        for (int i = 0; i < 60000; i++) {
            var n = new Node { Id = seed * 1000003 + i, Next = keep[(i * 7) & 255] }; n.Check = ~n.Id; if (n.Next != null) n.Next.Next = null;
            if ((i & 7) == 0) { n.Data = new byte[(i & 1023) + 1]; n.Data[i & 1023] = (byte)i; }
            keep[i & 255] = n; string s = n.Id.ToString(); if (int.Parse(s) != n.Id) Interlocked.Increment(ref bad);
            var q = keep[(i * 13) & 255]; if (q != null && (q.Check != ~q.Id || (q.Next != null && q.Next.Check != ~q.Next.Id))) Interlocked.Increment(ref bad);
            if ((i & 63) == 0) lock (n) Monitor.Pulse(n);
        }
        foreach (var n in keep) if (n.Check != ~n.Id) Interlocked.Increment(ref bad);
    }
    static void Main() {
        var gc = new Thread(() => { while (!stop) GC.Collect(); }); gc.IsBackground = true; gc.Start();
        var ts = new List<Thread>(); for (int i = 1; i <= 4; i++) { var t = new Thread(Work); t.Start(i); ts.Add(t); }
        foreach (var t in ts) t.Join(); stop = true; gc.Join();
        Console.WriteLine("sai: " + bad);
    }
}
