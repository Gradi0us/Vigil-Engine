// ref:System.Windows.Forms.dll
// ref:System.Drawing.dll
// Hộp mở tệp của WinForms: đường mới (IFileOpenDialog) và đường cũ (GetOpenFileName kèm hàm móc, khi ShowHelp bật); FileOk có thể từ chối. filedialog.in bấm Enter đều đặn
using System; using System.IO; using System.Windows.Forms;
class P {
    static void Hop(bool cu, bool nhieu, bool tuchoi) {
        var d = new OpenFileDialog { Multiselect = nhieu, ShowHelp = cu, Filter = "x|*.x|all|*.*", FilterIndex = 2, FileName = "filedialog.exe", InitialDirectory = Environment.CurrentDirectory };
        d.FileOk += (s, e) => { Console.WriteLine("  FileOk " + Path.GetFileName(d.FileName) + " " + d.FileNames.Length); if (tuchoi) { tuchoi = false; e.Cancel = true; } };
        var r = d.ShowDialog();
        Console.WriteLine((cu ? "cũ " : "mới ") + r + " " + d.FileNames.Length + " " + d.SafeFileName + " loại " + d.FilterIndex);
    }
    [STAThread] static void Main() {
        Application.EnableVisualStyles();
        Console.WriteLine(SystemInformation.MouseHoverTime + " " + SystemInformation.MouseHoverSize + " " + SystemInformation.MenuShowDelay);
        Hop(false, true, false); Hop(false, false, true); Hop(true, true, false); Hop(true, false, true);
    }
}
