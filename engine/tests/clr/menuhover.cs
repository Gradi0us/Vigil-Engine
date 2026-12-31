// ref:System.Windows.Forms.dll
// ref:System.Drawing.dll
// Rê chuột trên trình đơn Windows Forms: MouseHoverTimer cần SPI_GETMOUSEHOVERTIME khác 0, nếu không mỗi lần rê là một ngoại lệ.
using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;

class MenuHover {
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr w, IntPtr l);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern bool SystemParametersInfoW(int act, int n, ref int v, int f);

    static void Param(string name, int act) {
        int v = -1; bool ok = SystemParametersInfoW(act, 0, ref v, 0); Console.WriteLine("{0}: {1} {2}", name, ok, v);
    }
    static void At(Control c, int msg, int w, Rectangle r) { SendMessageW(c.Handle, msg, (IntPtr)w, (IntPtr)((r.Y + r.Height / 2) << 16 | (r.X + 20))); }

    [STAThread]
    static void Main() {
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        Param("thời gian rê", 0x66); Param("bề rộng rê", 0x62); Param("bề cao rê", 0x64); Param("chờ trình đơn con", 0x6a); Param("bề rộng con nháy", 0x2006);
        Console.WriteLine(SystemInformation.MouseHoverTime);
        ContextMenuStrip m = new ContextMenuStrip();
        foreach (string s in new[] { "một", "hai", "ba" }) {
            ToolStripItem i = m.Items.Add(s);
            i.MouseEnter += (o, e) => Console.WriteLine("vào " + i.Text); i.Click += (o, e) => Console.WriteLine("bấm " + i.Text);
        }
        m.Closing += (o, e) => Console.WriteLine("đóng " + e.CloseReason);
        m.Show(new Point(100, 100));
        At(m, 0x200, 0, m.Items[0].Bounds); At(m, 0x200, 0, m.Items[1].Bounds);
        At(m, 0x201, 1, m.Items[1].Bounds); At(m, 0x202, 0, m.Items[1].Bounds);
        Console.WriteLine("còn hiện: " + m.Visible);
    }
}
