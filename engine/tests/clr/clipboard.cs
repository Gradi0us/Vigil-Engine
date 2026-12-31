// ref:System.Windows.Forms.dll
// ref:System.Drawing.dll
// Bộ nhớ tạm của Windows Forms: OleSetClipboard gọi ngược IDataObject và IEnumFORMATETC do lớp .NET cài đặt
// (tham số mảng có SizeParamIndex trong phương thức COM, và mảng chỉ có SizeConst).
using System;
using System.Collections.Specialized;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

class ClipboardTest {
    static void Try(string name, Func<object> f) {
        try { Console.WriteLine("{0}: {1}", name, f()); } catch (Exception e) { Console.WriteLine("{0}: {1} {2:x}", name, e.GetType().Name, e.HResult); }
    }
    [STAThread]
    static void Main() {
        foreach (bool keep in new[] { false, true }) {
            Console.WriteLine("giữ lại: " + keep);
            Try("chữ", () => { Clipboard.SetDataObject("xin chào ₫", keep); return Clipboard.GetText(); });
            Try("hai dạng", () => { DataObject d = new DataObject(); d.SetText("một", TextDataFormat.UnicodeText); d.SetText("<b>", TextDataFormat.Html); Clipboard.SetDataObject(d, keep); return Clipboard.GetText() + " " + Clipboard.GetText(TextDataFormat.Html).TrimEnd('\0'); });
            Try("luồng", () => { DataObject d = new DataObject(); d.SetData("Vigil riêng", false, new MemoryStream(new byte[] { 1, 2, 3 })); Clipboard.SetDataObject(d, keep); return Clipboard.ContainsData("Vigil riêng") + " " + ((Stream)Clipboard.GetData("Vigil riêng")).ReadByte(); });
            Try("đối tượng", () => { Clipboard.SetDataObject(new DataObject("Phiên bản", new Version(1, 2, 3)), keep); return Clipboard.GetData("Phiên bản"); });
        }
        Try("ảnh", () => { Bitmap b = new Bitmap(5, 6); b.SetPixel(2, 3, Color.Red); Clipboard.SetImage(b); Bitmap r = (Bitmap)Clipboard.GetImage(); return r.Size + " " + (r.GetPixel(2, 3).ToArgb() == Color.Red.ToArgb()); });
        Try("tệp", () => { Clipboard.SetFileDropList(new StringCollection { "C:\\a.txt", "C:\\b c.txt" }); StringCollection c = Clipboard.GetFileDropList(); return c.Count + " " + c[1]; });
        Try("xoá", () => { Clipboard.Clear(); return Clipboard.ContainsText() + " " + Clipboard.ContainsImage() + " [" + Clipboard.GetText() + "]"; });
    }
}
