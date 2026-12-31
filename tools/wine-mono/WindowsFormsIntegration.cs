// Phần nhỏ của WindowsFormsIntegration cho bản Wine Mono dựng không có WPF.
//
// Nhiều chương trình Windows Forms gọi WindowsFormsHost.EnableWindowsFormsInterop() lúc khởi động
// để cửa sổ WPF (nếu có) nhận được phím trong vòng lặp thông điệp của Windows Forms. Bản dựng này không có
// PresentationFramework nên không thể có cửa sổ WPF nào trong tiến trình: hàm không còn việc gì để làm.
// Mọi phần khác (tạo WindowsFormsHost, ElementHost...) cần WPF: cố ý KHÔNG khai báo, để chương trình
// nhận TypeLoadException/MissingMethodException rõ ràng thay vì một điều khiển giả không vẽ gì.
using System.Reflection;

[assembly: AssemblyTitle ("WindowsFormsIntegration.dll")]
[assembly: AssemblyDescription ("Vigil: WindowsFormsIntegration khi không có WPF")]
[assembly: AssemblyVersion ("4.0.0.0")]
[assembly: AssemblyFileVersion ("4.0.0.0")]

namespace System.Windows.Forms.Integration
{
    public static class WindowsFormsHost
    {
        public static void EnableWindowsFormsInterop () { }
    }
}
