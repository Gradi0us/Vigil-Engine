// ref:System.Drawing.dll
// GDI+ qua System.Drawing: các giá trị trong drawing.want là của GDI+ trên Windows, lấy từ bộ thử System.Drawing của Mono (viết theo .NET Framework thật).
using System; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging; using System.Globalization; using System.IO; using System.Text;
static class T {
    static string F(float v) { v = (float)Math.Round(v, 3); return (v == 0 ? 0 : v).ToString("0.###", CultureInfo.InvariantCulture); }
    static string M(Matrix m) { var b = new StringBuilder(); foreach (var e in m.Elements) b.Append(b.Length > 0 ? " " : "").Append(F(e)); return b.ToString(); }
    static string B(RectangleF r) { return F(r.X) + " " + F(r.Y) + " " + F(r.Width) + " " + F(r.Height); }
    static void Bad(string n, Action a) { try { a(); Console.WriteLine(n + ": không lỗi"); } catch (Exception e) { Console.WriteLine(n + ": " + e.GetType().Name); } }
    static void Main() {
        // dốc thẳng: hướng nằm trong Transform
        var r = new Rectangle(0, 0, 32, 32);
        foreach (var a in new[] { 0f, 22.5f, 45, 90, 135, 180, 270, 315 }) using (var g = new LinearGradientBrush(r, Color.Blue, Color.Red, a)) Console.WriteLine("dốc " + F(a) + ": " + M(g.Transform));
        using (var g = new LinearGradientBrush(new RectangleF(30, 60, 90, 50), Color.Blue, Color.Red, 15, true)) Console.WriteLine("dốc co giãn: " + M(g.Transform));
        using (var g = new LinearGradientBrush(new Point(100, 100), new Point(150, 225), Color.Black, Color.White)) Console.WriteLine("dốc hai điểm: " + M(g.Transform) + " | " + B(g.Rectangle));
        // điểm ảnh của dốc xiên phải đổi dần từ góc này sang góc kia
        using (var b = new Bitmap(32, 32)) { using (var g = Graphics.FromImage(b)) using (var k = new LinearGradientBrush(r, Color.FromArgb(0, 0, 0), Color.FromArgb(200, 200, 200), 45f)) g.FillRectangle(k, r); Console.WriteLine("chéo: " + (b.GetPixel(0, 0).R < 10) + " " + (Math.Abs(b.GetPixel(31, 0).R - 100) < 8) + " " + (Math.Abs(b.GetPixel(0, 31).R - 100) < 8) + " " + (b.GetPixel(31, 31).R > 190)); }
        // tham số sai
        var flat = new Matrix(123, 24, 82, 16, 47, 30); var odd = (MatrixOrder)int.MinValue;
        Bad("Multiply thứ tự lạ", () => new Matrix().Multiply(new Matrix(), odd)); Bad("Rotate thứ tự lạ", () => new Matrix().Rotate(10, odd));
        Bad("bút không khả nghịch", () => new Pen(Color.Red).Transform = flat); Bad("cọ không khả nghịch", () => new LinearGradientBrush(r, Color.Red, Color.Red, 0f).MultiplyTransform(flat));
        Bad("đa giác 2 điểm", () => new GraphicsPath().AddPolygon(new[] { new Point(1, 1), new Point(2, 2) }));
        Bad("nguồn tính bằng inch", () => { using (var b = new Bitmap(9, 9)) using (var g = Graphics.FromImage(b)) g.DrawImage(b, r, r, GraphicsUnit.Inch); });
        Bad("ma trận xám thiếu", () => new ImageAttributes().SetColorMatrix(new ColorMatrix(), ColorMatrixFlag.AltGrays));
        // đường
        using (var p = new GraphicsPath()) { p.AddRectangle(new Rectangle(1, 1, 0, 0)); Console.Write("chữ nhật rỗng: " + p.PointCount); p.AddRectangle(new Rectangle(10, 10, 20, 20)); Console.WriteLine(" " + p.PointCount + " " + p.IsVisible(9.4f, 9.4f) + p.IsVisible(9.5f, 9.5f) + p.IsVisible(29.5f, 29.4f)); }
        using (var p = new GraphicsPath()) { p.AddLine(0, 1, 2, 3); p.SetMarkers(); p.CloseFigure(); p.AddBezier(5, 6, 7, 8, 9, 10, 11, 12); p.CloseFigure(); p.Reverse(); Console.WriteLine("đảo: " + string.Join(" ", p.PathTypes)); }
        using (var p = new GraphicsPath()) { p.AddLine(10, 1, 14, 1); Console.WriteLine("viền: " + p.IsOutlineVisible(13.4f, 1, Pens.Red) + p.IsOutlineVisible(13.5f, 1, Pens.Red)); }
        using (var p = new GraphicsPath()) { p.AddRectangle(new Rectangle(-4194304, -4194304, 8388608, 8388608)); using (var b = new Bitmap(4, 4)) using (var g = Graphics.FromImage(b)) Console.WriteLine("vùng từ chữ nhật cực đại: " + new Region(p).IsInfinite(g)); }
        using (var p = new GraphicsPath()) { p.AddString("mo", FontFamily.GenericSansSerif, 0, 10, new Point(20, 20), StringFormat.GenericDefault); p.AddLine(10, 10, 20, 20); int marks = 0; foreach (var t in p.PathTypes) if ((t & 0x20) != 0) marks++; var y = p.PathTypes; Console.WriteLine("chuỗi: " + marks + " dấu, " + (y[y.Length - 3] & 0xe0) + " " + y[y.Length - 2] + " " + y[y.Length - 1]); }
        using (var b = new Bitmap(4, 4)) using (var g = Graphics.FromImage(b)) using (var f = new Font("Arial", 10)) using (var n = new StringFormat()) {
            Func<string, RectangleF, int, int, RectangleF> at = (q, box, i, k) => { n.SetMeasurableCharacterRanges(new[] { new CharacterRange(i, k) }); return g.MeasureCharacterRanges(q, f, box, n)[0].GetBounds(g); };
            var wide = new RectangleF(0, 0, 300, 100); Console.Write("đo chữ: " + (at("ab  ", wide, 2, 2).Width == 0) + " " + (at("ab", wide, 0, 2).Width > 0)); n.FormatFlags = StringFormatFlags.MeasureTrailingSpaces; Console.WriteLine(" " + (at("ab  ", wide, 2, 2).Width > 0));
            n.FormatFlags = StringFormatFlags.DirectionVertical; var l1 = at("a\nb", wide, 0, 1); var l2 = at("a\nb", wide, 2, 1); n.LineAlignment = StringAlignment.Far; Console.WriteLine("chữ dọc: " + (l1.X < l2.X) + " " + (l1.X < at("a\nb", wide, 0, 1).X));
            Bad("khoảng quá dài", () => at("ab", wide, 0, 3));
        }
        using (var b = new Bitmap(3, 3, PixelFormat.Format64bppPArgb)) Console.WriteLine(b.PixelFormat);
        using (var b = new Bitmap(20, 20)) using (var g = Graphics.FromImage(b)) { g.DrawCurve(Pens.Black, new[] { new Point(0, 0), new Point(15, 5), new Point(5, 15) }, float.MaxValue); Console.WriteLine("độ căng tràn: " + b.GetPixel(0, 0).A + b.GetPixel(15, 5).A); }
        // bút nét đứt
        using (var p = new Pen(Color.Red)) { p.DashStyle = DashStyle.DashDot; p.DashStyle = DashStyle.Custom; Console.WriteLine("nét: " + string.Join(" ", p.DashPattern)); }
        // vùng cắt dưới phép xoay và khung chứa
        using (var b = new Bitmap(20, 20)) using (var g = Graphics.FromImage(b)) {
            g.Clip = new Region(new Rectangle(0, 0, 8, 8)); g.RotateTransform(90); Console.WriteLine("cắt xoay: " + B(g.ClipBounds) + " | " + B(g.Clip.GetBounds(g))); g.ResetTransform();
            var c = g.BeginContainer(); Console.Write("khung: " + g.Clip.IsInfinite(g)); g.FillRectangle(Brushes.Red, 0, 0, 20, 20); g.EndContainer(c);
            Console.WriteLine(" " + (b.GetPixel(7, 7).ToArgb() == Color.Red.ToArgb()) + " " + b.GetPixel(8, 8).ToArgb() + " " + B(g.ClipBounds));
            var h = g.GetHdc(); g.ReleaseHdc(h); var h2 = g.GetHdc(); g.ReleaseHdc(h2); Console.WriteLine("cùng HDC: " + (h == h2));
        }
        // ma trận màu
        using (var b = new Bitmap(1, 1)) using (var o = new Bitmap(1, 1)) using (var g = Graphics.FromImage(o)) {
            b.SetPixel(0, 0, Color.Gray); var a = new ImageAttributes(); var m = new ColorMatrix(); m.Matrix00 = 2; var gm = new ColorMatrix(); gm.Matrix11 = 0;
            foreach (ColorMatrixFlag f in new[] { ColorMatrixFlag.Default, ColorMatrixFlag.SkipGrays, ColorMatrixFlag.AltGrays }) { a.SetColorMatrices(m, gm, f); g.Clear(Color.Transparent); g.DrawImage(b, new Rectangle(0, 0, 1, 1), 0, 0, 1, 1, GraphicsUnit.Pixel, a); Console.WriteLine(f + ": " + o.GetPixel(0, 0).ToArgb().ToString("x8")); }
        }
        Console.WriteLine("bộ giải mã: " + ImageCodecInfo.GetImageDecoders().Length + " bộ ghi: " + ImageCodecInfo.GetImageEncoders().Length);
        using (var b = new Bitmap(4, 4, PixelFormat.Format32bppRgb)) { var s = new MemoryStream(); b.Save(s, ImageFormat.Png); s.Position = 0; using (var q = new Bitmap(s)) Console.WriteLine("png: " + q.PixelFormat + " " + q.GetPixel(1, 1).A); }
        // JPEG 4:2:0: từng điểm ảnh phải trùng thư viện JPEG chuẩn (GDI+ cũng cho đúng các giá trị đó)
        using (var q = new Bitmap(new MemoryStream(Convert.FromBase64String("/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAA0JCgsKCA0LCgsODg0PEyAVExISEyccHhcgLikxMC4pLSwzOko+MzZGNywtQFdBRkxOUlNSMj5aYVpQYEpRUk//2wBDAQ4ODhMREyYVFSZPNS01T09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT0//wAARCAANABMDASIAAhEBAxEB/8QAFgABAQEAAAAAAAAAAAAAAAAABQAE/8QAJRAAAAQFAgcAAAAAAAAAAAAAAAQFEQECAxMiBjESFCEjYZLS/8QAFgEBAQEAAAAAAAAAAAAAAAAABQQG/8QAHhEAAQQCAwEAAAAAAAAAAAAAAQADBAUCERIhQZH/2gAMAwEAAhEDEQA/ABSiXtiGiiazYhYsTp9BjOL1NNUapTkrltsrrO8IR2byF5li6ScW+yoamU6/lxbGytUqdjDEQOl1Qe4Ydgp6TfQgEbGVtbAR5WvPq//Z")))) { uint h = 0; for (int y = 0; y < q.Height; y++) for (int x = 0; x < q.Width; x++) { var c = q.GetPixel(x, y); h = ((h * 31 + c.R) * 31 + c.G) * 31 + c.B; } Console.WriteLine("jpeg: " + q.Size + " " + h); }
        // metafile: ghi, đọc phần đầu, phát lại, lưu thành ảnh; tệp chỉ có nội dung sau khi đóng Graphics
        var name = Path.Combine(Path.GetTempPath(), "drawing-test.emf"); Metafile mf; using (var b = new Bitmap(50, 50)) using (var g = Graphics.FromImage(b)) { var dc = g.GetHdc(); mf = new Metafile(name, dc, new Rectangle(0, 0, 50, 40), MetafileFrameUnit.Pixel, EmfType.EmfOnly); g.ReleaseHdc(dc); }
        using (var g = Graphics.FromImage(mf)) { g.FillRectangle(Brushes.Red, 0, 0, 25, 40); using (var k = new SolidBrush(Color.FromArgb(128, 0, 0, 255))) g.FillRectangle(k, 25, 0, 25, 20); g.FillEllipse(Brushes.Lime, 30, 25, 12, 12); Console.WriteLine("metafile: " + new FileInfo(name).Length); }
        Bad("ghi lần hai", () => Graphics.FromImage(mf)); mf.Dispose();
        using (var m = new Metafile(name)) using (var b = new Bitmap(100, 80)) { var mh = m.GetMetafileHeader(); Console.WriteLine(mh.Type + " " + mh.Bounds + " " + (mh.MetafileSize == new FileInfo(name).Length) + " " + F(mh.DpiX)); using (var g = Graphics.FromImage(b)) g.DrawImage(m, 0, 0, 100, 80);
            Console.WriteLine("phát: " + b.GetPixel(10, 10).ToArgb().ToString("x8") + " " + b.GetPixel(90, 5).A + " " + b.GetPixel(90, 5).B + " " + b.GetPixel(72, 62).ToArgb().ToString("x8") + " " + b.GetPixel(98, 78).A); var s = new MemoryStream(); m.Save(s, ImageFormat.Png); s.Position = 0; using (var q = new Bitmap(s)) Console.WriteLine("lưu: " + (q.GetPixel(5, 5).ToArgb() == Color.Red.ToArgb())); }
        File.Delete(name);
        using (var b = new Bitmap(10, 10)) using (var g = Graphics.FromImage(b)) using (var f = new Font("Arial", 12)) { var h = f.GetHeight(g); g.PageScale = 3; Console.WriteLine("chiều cao chữ: " + (Math.Abs(h - f.GetHeight(g)) < .01f)); }
    }
}
