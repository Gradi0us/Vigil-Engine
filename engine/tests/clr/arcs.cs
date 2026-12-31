// ref:System.Drawing.dll
// Cung của GraphicsPath bắt đầu ở mọi góc phần tư: 180 độ từng thành cả vòng, nên hình chữ nhật bo góc bị khuyết bên trái.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;

class Arcs {
    static void Main() {
        for (int start = -450; start <= 720; start += 45)
            foreach (int sweep in new[] { 90, -90, 180 })
                using (GraphicsPath p = new GraphicsPath()) {
                    p.AddArc(100, 200, 80, 80, start, sweep);
                    PointF[] q = p.PathPoints; PointF a = q[0], b = q[q.Length - 1];
                    Console.WriteLine("{0} {1}: {2} điểm, {3} {4} tới {5} {6}", start, sweep, q.Length, Math.Round(a.X), Math.Round(a.Y), Math.Round(b.X), Math.Round(b.Y));
                }
        using (GraphicsPath p = new GraphicsPath()) {
            const int x = 5, y = 5, w = 80, h = 14, d = 4;
            p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90); p.CloseFigure();
            Console.WriteLine("bo góc: {0} điểm, trong {1} {2}, ngoài {3}", p.PointCount, p.IsVisible(8, 8), p.IsVisible(8, 16), p.IsVisible(3, 8));
        }
    }
}
