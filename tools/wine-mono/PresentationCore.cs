// Phần của PresentationCore không cần bộ vẽ WPF, cho bản Wine Mono dựng không có WPF.
//
// Nhiều thư viện Windows Forms (Dapplo.Windows, thư viện biểu tượng khay, phím nóng...) dùng HwndSource như một cửa sổ
// Win32 ẩn để nhận thông điệp, hoặc chỉ nhắc tới tên một kiểu của WPF. Ở đây là phần đó, làm thật bằng user32:
// HwndSource (cửa sổ và chuỗi hook), HwndSourceParameters, HwndSourceHook, DataFormats.
// Phần cần vẽ (RootVisual, CompositionTarget, tạo và giải mã ảnh, Window...) cố ý KHÔNG khai báo:
// chương trình WPF nhận MissingMethodException/TypeLoadException/FileNotFoundException rõ ràng, không có hình giả.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Threading;

[assembly: AssemblyTitle ("PresentationCore.dll")]
[assembly: AssemblyDescription ("Vigil: phần PresentationCore không cần bộ vẽ WPF")]
[assembly: AssemblyVersion ("4.0.0.0")]
[assembly: AssemblyFileVersion ("4.0.0.0")]

namespace System.Windows
{
    public abstract class PresentationSource : DispatcherObject
    {
        internal PresentationSource () { }

        public abstract bool IsDisposed { get; }
    }

    public sealed class DataFormat
    {
        public DataFormat (string name, int id)
        {
            if (name == null) throw new ArgumentNullException ("name");
            if (name.Length == 0) throw new ArgumentException ("name");
            Name = name; Id = id;
        }
        public string Name { get; private set; }
        public int Id { get; private set; }
    }

    public static class DataFormats
    {
        public static readonly string Text = "Text", UnicodeText = "UnicodeText", Dib = "DeviceIndependentBitmap", Bitmap = "Bitmap",
            EnhancedMetafile = "EnhancedMetafile", MetafilePicture = "MetaFilePict", SymbolicLink = "SymbolicLink", Dif = "DataInterchangeFormat",
            Tiff = "TaggedImageFileFormat", OemText = "OEMText", Palette = "Palette", PenData = "PenData", Riff = "RiffAudio", WaveAudio = "WaveAudio",
            FileDrop = "FileDrop", Locale = "Locale", Html = "HTML Format", Rtf = "Rich Text Format", CommaSeparatedValue = "CSV",
            StringFormat = typeof (string).FullName, Serializable = "PersistentObject", Xaml = "Xaml", XamlPackage = "XamlPackage";

        // Tên của .NET cho các dạng có số cố định trong Windows
        static readonly Dictionary<string, int> known = new Dictionary<string, int> (StringComparer.OrdinalIgnoreCase) {
            { "Text", 1 }, { "Bitmap", 2 }, { "MetaFilePict", 3 }, { "SymbolicLink", 4 }, { "DataInterchangeFormat", 5 }, { "TaggedImageFileFormat", 6 },
            { "OEMText", 7 }, { "DeviceIndependentBitmap", 8 }, { "Palette", 9 }, { "PenData", 10 }, { "RiffAudio", 11 }, { "WaveAudio", 12 },
            { "UnicodeText", 13 }, { "EnhancedMetafile", 14 }, { "FileDrop", 15 }, { "Locale", 16 } };

        [DllImport ("user32", CharSet = CharSet.Unicode, SetLastError = true)] static extern int RegisterClipboardFormatW (string name);
        [DllImport ("user32", CharSet = CharSet.Unicode)] static extern int GetClipboardFormatNameW (int id, System.Text.StringBuilder name, int size);

        public static DataFormat GetDataFormat (string format)
        {
            if (format == null) throw new ArgumentNullException ("format");
            if (format.Length == 0) throw new ArgumentException ("format");
            foreach (KeyValuePair<string, int> k in known)
                if (string.Equals (k.Key, format, StringComparison.OrdinalIgnoreCase)) return new DataFormat (k.Key, k.Value);
            int id = RegisterClipboardFormatW (format);
            if (id == 0) throw new Win32Exception ();
            return new DataFormat (format, id);
        }

        public static DataFormat GetDataFormat (int id)
        {
            foreach (KeyValuePair<string, int> k in known)
                if (k.Value == id) return new DataFormat (k.Key, id);
            var name = new System.Text.StringBuilder (256);
            return new DataFormat (GetClipboardFormatNameW (id, name, name.Capacity) > 0 ? name.ToString () : "Format" + id, id);
        }
    }
}

namespace System.Windows.Media
{
    public abstract class ImageSource : DependencyObject
    {
        internal ImageSource () { }
    }
}

namespace System.Windows.Media.Imaging
{
    // Chỉ có tên kiểu, để so kiểu (typeof) được. Không có cách nào tạo ra một BitmapSource ở bản dựng này.
    public abstract class BitmapSource : ImageSource
    {
        internal BitmapSource () { }
    }
}

namespace System.Windows.Interop
{
    public delegate IntPtr HwndSourceHook (IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled);

    public interface IWin32Window
    {
        IntPtr Handle { get; }
    }

    public struct HwndSourceParameters
    {
        int width, height, x, y;
        bool sized, placed;

        public HwndSourceParameters (string name) : this ()
        {
            WindowStyle = 0x10000000 | 0x00CF0000 | 0x02000000; // WS_VISIBLE | WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN
            WindowName = name;
            width = height = x = y = CW_USEDEFAULT;
        }
        public HwndSourceParameters (string name, int width, int height) : this (name) { Width = width; Height = height; }

        internal const int CW_USEDEFAULT = unchecked ((int) 0x80000000);

        public int WindowClassStyle { get; set; }
        public int WindowStyle { get; set; }
        public int ExtendedWindowStyle { get; set; }
        public string WindowName { get; set; }
        public IntPtr ParentWindow { get; set; }
        public HwndSourceHook HwndSourceHook { get; set; }
        public bool AcquireHwndFocusInMenuMode { get; set; }
        public int PositionX { get { return x; } set { x = value; placed = true; } }
        public int PositionY { get { return y; } set { y = value; placed = true; } }
        public int Width { get { return width; } set { width = value; sized = true; } }
        public int Height { get { return height; } set { height = value; sized = true; } }
        public bool HasAssignedSize { get { return sized; } }
        internal bool HasAssignedPosition { get { return placed; } }
        public void SetPosition (int px, int py) { PositionX = px; PositionY = py; }
        public void SetSize (int w, int h) { Width = w; Height = h; }
    }

    // Một cửa sổ Win32 thật với chuỗi hook. Mọi thông điệp hook không nhận đều về DefWindowProc.
    public class HwndSource : PresentationSource, IDisposable, IWin32Window
    {
        delegate IntPtr WndProc (IntPtr hwnd, int msg, IntPtr w, IntPtr l);

        [StructLayout (LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct WNDCLASSEX
        {
            public int cbSize, style;
            public WndProc lpfnWndProc;
            public int cbClsExtra, cbWndExtra;
            public IntPtr hInstance, hIcon, hCursor, hbrBackground;
            public string lpszMenuName, lpszClassName;
            public IntPtr hIconSm;
        }

        [DllImport ("user32", CharSet = CharSet.Unicode, SetLastError = true)] static extern ushort RegisterClassExW (ref WNDCLASSEX c);
        [DllImport ("user32", CharSet = CharSet.Unicode)] static extern bool UnregisterClassW (string name, IntPtr module);
        [DllImport ("user32", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern IntPtr CreateWindowExW (int ex, string cls, string name, int style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr module, IntPtr param);
        [DllImport ("user32")] static extern IntPtr DefWindowProcW (IntPtr hwnd, int msg, IntPtr w, IntPtr l);
        [DllImport ("user32")] static extern bool DestroyWindow (IntPtr hwnd);
        [DllImport ("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr GetModuleHandleW (string name);

        const int WM_NCDESTROY = 0x82;
        static readonly Dictionary<IntPtr, HwndSource> all = new Dictionary<IntPtr, HwndSource> ();
        static int serial;

        readonly WndProc proc; // giữ sống tới khi cửa sổ mất
        readonly string cls;
        readonly bool restore_focus;
        HwndSourceHook hooks; // gắn sau chạy trước
        IntPtr handle;
        bool disposed;

        public event EventHandler Disposed;

        public HwndSource (HwndSourceParameters p)
        {
            restore_focus = p.AcquireHwndFocusInMenuMode;
            proc = Dispatch;
            IntPtr module = GetModuleHandleW (null);
            cls = "HwndWrapper[" + AppDomain.CurrentDomain.FriendlyName + ";" + System.Threading.Thread.CurrentThread.Name + ";" + System.Threading.Interlocked.Increment (ref serial) + "]";
            if (cls.Length > 255) cls = cls.Substring (0, 100) + cls.Substring (cls.Length - 100);
            var c = new WNDCLASSEX { cbSize = Marshal.SizeOf (typeof (WNDCLASSEX)), style = p.WindowClassStyle, lpfnWndProc = proc, hInstance = module, lpszClassName = cls };
            if (RegisterClassExW (ref c) == 0) throw new Win32Exception ();
            hooks = p.HwndSourceHook;
            int none = HwndSourceParameters.CW_USEDEFAULT;
            IntPtr h = CreateWindowExW (p.ExtendedWindowStyle, cls, p.WindowName ?? "", p.WindowStyle, p.HasAssignedPosition ? p.PositionX : none, p.HasAssignedPosition ? p.PositionY : none,
                p.HasAssignedSize ? p.Width : none, p.HasAssignedSize ? p.Height : none, p.ParentWindow, IntPtr.Zero, module, IntPtr.Zero);
            if (h == IntPtr.Zero) {
                var e = new Win32Exception (); UnregisterClassW (cls, module);
                throw e;
            }
            handle = h;
            lock (all) all [h] = this;
        }
        public HwndSource (int classStyle, int style, int exStyle, int x, int y, string name, IntPtr parent)
            : this (Make (classStyle, style, exStyle, x, y, name, parent)) { }
        public HwndSource (int classStyle, int style, int exStyle, int x, int y, int width, int height, string name, IntPtr parent)
            : this (Sized (Make (classStyle, style, exStyle, x, y, name, parent), width, height)) { }

        static HwndSourceParameters Make (int classStyle, int style, int exStyle, int x, int y, string name, IntPtr parent)
        {
            var p = new HwndSourceParameters (name) { WindowClassStyle = classStyle, WindowStyle = style, ExtendedWindowStyle = exStyle, ParentWindow = parent };
            p.SetPosition (x, y);
            return p;
        }
        static HwndSourceParameters Sized (HwndSourceParameters p, int w, int h) { p.SetSize (w, h); return p; }

        public static HwndSource FromHwnd (IntPtr hwnd)
        {
            HwndSource s;
            lock (all) return all.TryGetValue (hwnd, out s) ? s : null;
        }

        public IntPtr Handle { get { return handle; } }
        public override bool IsDisposed { get { return disposed; } }
        public bool AcquireHwndFocusInMenuMode { get { return restore_focus; } }

        public void AddHook (HwndSourceHook hook)
        {
            if (hook == null) throw new ArgumentNullException ("hook");
            Check ();
            hooks = (HwndSourceHook) Delegate.Combine (hook, hooks);
        }
        public void RemoveHook (HwndSourceHook hook) { hooks = (HwndSourceHook) Delegate.Remove (hooks, hook); }

        void Check ()
        {
            VerifyAccess ();
            if (disposed) throw new ObjectDisposedException (null);
        }

        IntPtr Dispatch (IntPtr hwnd, int msg, IntPtr w, IntPtr l)
        {
            HwndSourceHook now = hooks;
            if (now != null)
                foreach (HwndSourceHook h in now.GetInvocationList ()) {
                    bool handled = false;
                    IntPtr r = h (hwnd, msg, w, l, ref handled);
                    if (handled) return r;
                }
            if (msg == WM_NCDESTROY) {
                IntPtr r = DefWindowProcW (hwnd, msg, w, l);
                lock (all) all.Remove (hwnd);
                handle = IntPtr.Zero;
                Close ();
                return r;
            }
            return DefWindowProcW (hwnd, msg, w, l);
        }

        void Close () // đúng một lần, dù cửa sổ tự mất hay do Dispose
        {
            if (disposed) return;
            disposed = true;
            EventHandler e = Disposed; Disposed = null;
            if (e != null) e (this, EventArgs.Empty);
        }

        public void Dispose ()
        {
            if (disposed) return;
            VerifyAccess ();
            IntPtr h = handle;
            Close ();
            hooks = null;
            if (h != IntPtr.Zero) DestroyWindow (h);
            UnregisterClassW (cls, GetModuleHandleW (null));
            GC.SuppressFinalize (this);
        }
    }
}
