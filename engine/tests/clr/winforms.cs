// ref:System.Windows.Forms.dll
// ref:System.Drawing.dll
// WinForms trên bộ chạy tự viết: MDI, ô chữ một dòng, danh sách, con trỏ chuột đọc qua IPicture, bộ nhớ tạm OLE (mảng LPArray trong lời gọi COM vào .NET).
// Đáp án .want ghi theo tài liệu và bộ thử WinForms của Mono, vì Mono của máy không có màn hình.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;
[Serializable] class Thing { public string Name; public int Id; }
static class P {
    static void Mdi() {
        using (var f = new Form()) {
            f.Text = "cha"; f.IsMdiContainer = true;
            var a = new Form { Text = "một", MdiParent = f }; var b = new Form { Text = "hai", MdiParent = f };
            int on = 0, off = 0; a.Activated += delegate { on++; }; a.Deactivate += delegate { off++; };
            f.Show(); a.Show(); b.Show();
            Console.WriteLine("{0} {1} {2}", f.ActiveMdiChild == b, on, off);
            a.Activate(); Console.WriteLine("{0} {1} {2}", f.ActiveMdiChild == a, on, off);
            a.WindowState = FormWindowState.Maximized; Console.WriteLine(f.Text);
            b.Activate(); Console.WriteLine("{0} {1} {2}", a.WindowState, b.WindowState, f.Text); // phóng to đi theo con đang hoạt động
            b.Close(); Console.WriteLine("{0} {1}", f.ActiveMdiChild == a, f.MdiChildren.Length);
            var c = new Form { Text = "ba", MdiParent = f, WindowState = FormWindowState.Maximized }; c.Show();
            Console.WriteLine("{0} {1}", c.WindowState, f.Text);
        }
    }
    static void Text() {
        var t = new TextBox(); t.CreateControl(); t.Text = "ha"; t.AppendText("hi\r\n\r\n"); t.AppendText("ho\r\n");
        Console.WriteLine("{0} {1}", t.Text.Replace("\r\n", "|"), t.Lines.Length);
        t.SelectAll(); t.Cut(); t.Modified = false; t.Undo(); Console.WriteLine("{0} {1}", t.Modified, t.TextLength);
    }
    static void List() {
        using (var f = new Form()) {
            var l = new ListView { View = View.Details }; l.Columns.Add("cột"); f.Controls.Add(l);
            foreach (var s in "ABCD") l.Items.Add(s.ToString());
            f.Show(); int width = 0, sel = 0; l.ColumnWidthChanged += (s, e) => width++; l.SelectedIndexChanged += delegate { sel++; };
            l.Columns[0].Width = 100; l.Items[1].Focused = true; l.Items[1].Selected = true; l.Items.RemoveAt(1);
            Console.WriteLine("{0} {1} {2}", width, sel, l.FocusedItem == null ? "không" : l.FocusedItem.Text);
            l.Items[2].Focused = true; l.Items.RemoveAt(2); Console.WriteLine(l.FocusedItem == null ? "không" : l.FocusedItem.Text);
            l.Columns[0].Width = 10; l.Columns.Add("hai").Width = -2; Console.WriteLine(l.Columns[1].Width == l.ClientSize.Width - 10); // cột cuối lấp hết chỗ trống
        }
    }
    static byte[] Cur() { // con trỏ 32x32 1 bit, điểm nóng 5,7
        var m = new MemoryStream(); var w = new BinaryWriter(m);
        w.Write((short)0); w.Write((short)2); w.Write((short)1); w.Write((byte)32); w.Write((byte)32); w.Write((short)0); w.Write((short)5); w.Write((short)7); w.Write(40 + 8 + 256); w.Write(22);
        w.Write(40); w.Write(32); w.Write(64); w.Write((short)1); w.Write((short)1); for (int i = 0; i < 6; i++) w.Write(0);
        w.Write(0); w.Write(0xffffff); w.Write(new byte[128]); for (int i = 0; i < 128; i++) w.Write((byte)0xff);
        return m.ToArray();
    }
    static void Cursors_() {
        var c = new Cursor(new MemoryStream(Cur())); Console.WriteLine("{0} {1}", c.HotSpot, c.Size);
        Console.WriteLine(Cursors.Hand.Handle != IntPtr.Zero && Cursors.VSplit.Handle != Cursors.HSplit.Handle);
        try { new Cursor(new MemoryStream(new byte[64])); } catch (ArgumentException e) { Console.WriteLine(e.ParamName); }
    }
    static void Clip() {
        Clipboard.SetText("xin chào"); Console.WriteLine("{0} {1}", Clipboard.GetText(), Clipboard.ContainsText(TextDataFormat.Rtf));
        var d = new DataObject(); d.SetData(DataFormats.Rtf, @"{\rtf1 a}"); d.SetData(DataFormats.UnicodeText, "a"); Clipboard.SetDataObject(d, true);
        Console.WriteLine("{0} {1} {2}", Clipboard.GetText(TextDataFormat.Rtf), Clipboard.GetText(), Clipboard.ContainsText(TextDataFormat.Text));
        Clipboard.SetData("Vigil.Thing", new Thing { Name = "n", Id = -3 }); var t = (Thing)Clipboard.GetData("Vigil.Thing"); Console.WriteLine("{0} {1} [{2}]", t.Name, t.Id, Clipboard.GetText());
        Clipboard.Clear(); Console.WriteLine(Clipboard.ContainsText());
    }
    static void Sizes() { // số đo phông mặc định và thẻ rỗng
        Console.WriteLine("{0} {1} {2}", Control.DefaultFont.Height, new TextBox().PreferredHeight, new System.Drawing.Font("Arial", 10).FontFamily.GetLineSpacing(0));
        var t = new TabControl { SizeMode = TabSizeMode.Fixed }; t.CreateControl(); Console.Write("{0} ", t.ItemSize); t.TabPages.Add("A"); Console.WriteLine(t.ItemSize);
        var b = new ComboBox(); using (var f = new Form()) { f.Controls.Add(b); b.Text = "abc"; f.Show(); Console.WriteLine(b.SelectedText); }
    }
    [STAThread] static void Main() { Mdi(); Text(); List(); Cursors_(); Clip(); Sizes(); }
}
