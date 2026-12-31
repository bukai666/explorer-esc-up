using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace ExplorerEscUp
{
    /// <summary>
    /// Background helper for Windows File Explorer. While a File Explorer window is
    /// in the foreground and the user is not typing in an editable field or using a
    /// menu, an unmodified Esc key navigates that window to its parent folder.
    /// All other Esc presses pass through to the normal foreground window.
    /// </summary>
    static class Program
    {
        const int WM_TIMER = 0x0113;
        const int WM_HOTKEY = 0x0312;
        const int HOTKEY_ID = 0xB001;
        const int TIMER_ID = 1;
        const uint MOD_NOREPEAT = 0x4000;
        const int VK_ESCAPE = 0x1B;
        const int VK_MENU = 0x12;
        const int VK_UP = 0x26;
        const int VK_SHIFT = 0x10;
        const int VK_CONTROL = 0x11;
        const int VK_LWIN = 0x5B;
        const int VK_RWIN = 0x5C;
        const uint KEYEVENTF_KEYUP = 0x0002;
        const uint GUI_INMENUMODE = 0x0004;
        const uint GUI_SYSTEMMENUMODE = 0x0008;
        const uint GUI_POPUPMENU = 0x0040;

        [StructLayout(LayoutKind.Sequential)]
        struct MSG
        {
            public IntPtr hwnd;
            public uint message;
            public IntPtr wParam;
            public IntPtr lParam;
            public uint time;
            public int ptX;
            public int ptY;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct RECT
        {
            public int left;
            public int top;
            public int right;
            public int bottom;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct GUITHREADINFO
        {
            public int cbSize;
            public uint flags;
            public IntPtr hwndActive;
            public IntPtr hwndFocus;
            public IntPtr hwndCapture;
            public IntPtr hwndMenuOwner;
            public IntPtr hwndMoveSize;
            public IntPtr hwndCaret;
            public RECT rcCaret;
        }

        [DllImport("user32.dll", SetLastError = true)]
        static extern bool RegisterHotKey(IntPtr hWnd, int id, uint fsModifiers, uint vk);
        [DllImport("user32.dll", SetLastError = true)]
        static extern bool UnregisterHotKey(IntPtr hWnd, int id);
        [DllImport("user32.dll", SetLastError = true)]
        static extern UIntPtr SetTimer(IntPtr hWnd, UIntPtr nIDEvent, uint uElapse, IntPtr lpTimerFunc);
        [DllImport("user32.dll", SetLastError = true)]
        static extern bool KillTimer(IntPtr hWnd, UIntPtr uIDEvent);
        [DllImport("user32.dll")]
        static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern int GetClassName(IntPtr hWnd, StringBuilder lpClassName, int nMaxCount);
        [DllImport("user32.dll")]
        static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
        [DllImport("user32.dll")]
        static extern bool GetGUIThreadInfo(uint idThread, ref GUITHREADINFO lpgui);
        [DllImport("user32.dll")]
        static extern short GetAsyncKeyState(int vKey);
        [DllImport("user32.dll")]
        static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);
        [DllImport("user32.dll")]
        static extern int GetMessage(out MSG lpMsg, IntPtr hWnd, uint wMsgFilterMin, uint wMsgFilterMax);
        [DllImport("user32.dll")]
        static extern bool TranslateMessage(ref MSG lpMsg);
        [DllImport("user32.dll")]
        static extern IntPtr DispatchMessage(ref MSG lpMsg);

        static bool _registered = false;
        static string _logPath = null;
        static string _lastFailed = "";
        static UIntPtr _timerId = UIntPtr.Zero;

        [STAThread]
        static int Main(string[] args)
        {
            bool createdNew;
            using (Mutex mutex = new Mutex(true, "Local\\ExplorerEscUp.SingleInstance", out createdNew))
            {
                if (!createdNew) return 0; // already running

                for (int i = 0; i < args.Length; i++)
                {
                    if (args[i] == "--log" && i + 1 < args.Length) _logPath = args[++i];
                }

                _timerId = SetTimer(IntPtr.Zero, (UIntPtr)TIMER_ID, 50, IntPtr.Zero);
                Log("started timer=" + _timerId.ToUInt64());
                if (_timerId == UIntPtr.Zero) return 1;

                MSG msg;
                int ret;
                while ((ret = GetMessage(out msg, IntPtr.Zero, 0, 0)) > 0)
                {
                    if (msg.message == WM_TIMER && msg.wParam.ToInt64() == (long)_timerId.ToUInt64())
                    {
                        UpdateRegistration();
                    }
                    else if (msg.message == WM_HOTKEY && msg.wParam.ToInt64() == HOTKEY_ID)
                    {
                        OnHotkey();
                    }
                    else
                    {
                        TranslateMessage(ref msg);
                        DispatchMessage(ref msg);
                    }
                }
                if (_registered) { UnregisterHotKey(IntPtr.Zero, HOTKEY_ID); _registered = false; }
                KillTimer(IntPtr.Zero, _timerId);
                Log("message loop ended: " + ret + " err=" + Marshal.GetLastWin32Error());
            }
            return 0;
        }

        static void Log(string s)
        {
            if (_logPath == null) return;
            try { File.AppendAllText(_logPath, DateTime.Now.ToString("HH:mm:ss.fff") + " " + s + Environment.NewLine); }
            catch { }
        }

        static string ClassOf(IntPtr h)
        {
            if (h == IntPtr.Zero) return "";
            StringBuilder sb = new StringBuilder(256);
            GetClassName(h, sb, sb.Capacity);
            return sb.ToString();
        }

        static bool IsExplorerWindow(IntPtr fg)
        {
            if (fg == IntPtr.Zero) return false;
            string cls = ClassOf(fg);
            return cls == "CabinetWClass" || cls == "ExploreWClass";
        }

        static bool GetGuiInfo(IntPtr fg, out GUITHREADINFO gti)
        {
            gti = new GUITHREADINFO();
            gti.cbSize = Marshal.SizeOf(typeof(GUITHREADINFO));
            uint pid;
            uint tid = GetWindowThreadProcessId(fg, out pid);
            if (tid == 0) return false;
            return GetGUIThreadInfo(tid, ref gti);
        }

        static bool IsEditorClass(string cls)
        {
            if (string.IsNullOrEmpty(cls)) return false;
            string lower = cls.ToLowerInvariant();
            return lower == "edit" || lower.Contains("richedit") ||
                   lower.Contains("textbox") || lower.Contains("searchbox") ||
                   lower.Contains("searchedit");
        }

        // Returns true when Esc belongs to an in-place editor, a menu, or a move/size operation inside Explorer.
        static bool ShouldPassThrough(IntPtr fg)
        {
            GUITHREADINFO gti;
            if (!GetGuiInfo(fg, out gti)) return false;
            if ((gti.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE | GUI_POPUPMENU)) != 0) return true;
            if (gti.hwndMenuOwner != IntPtr.Zero) return true;
            if (gti.hwndMoveSize != IntPtr.Zero) return true;
            return IsEditorClass(ClassOf(gti.hwndFocus));
        }

        static string FocusClass(IntPtr fg)
        {
            GUITHREADINFO gti;
            if (!GetGuiInfo(fg, out gti)) return "";
            return ClassOf(gti.hwndFocus) + "/flags=" + gti.flags;
        }

        static bool ModifierDown(int vk)
        {
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
        }

        static bool AnyModifierDown()
        {
            return ModifierDown(VK_SHIFT) || ModifierDown(VK_CONTROL) || ModifierDown(VK_MENU) ||
                   ModifierDown(VK_LWIN) || ModifierDown(VK_RWIN);
        }

        static void UpdateRegistration()
        {
            IntPtr fg = GetForegroundWindow();
            bool explorer = IsExplorerWindow(fg);
            bool want = explorer && !ShouldPassThrough(fg) && !AnyModifierDown();

            if (want && !_registered)
            {
                if (RegisterHotKey(IntPtr.Zero, HOTKEY_ID, MOD_NOREPEAT, VK_ESCAPE))
                {
                    _registered = true;
                    _lastFailed = "";
                    Log("registered fg=" + ClassOf(fg) + " focus=" + FocusClass(fg));
                }
                else
                {
                    int err = Marshal.GetLastWin32Error();
                    string key = err.ToString();
                    if (_lastFailed != key) { _lastFailed = key; Log("register failed err=" + err + " fg=" + ClassOf(fg)); }
                }
            }
            else if (!want && _registered)
            {
                UnregisterHotKey(IntPtr.Zero, HOTKEY_ID);
                _registered = false;
                Log("unregistered fg=" + ClassOf(fg) + " explorer=" + explorer + " focus=" + FocusClass(fg) + " mods=" + AnyModifierDown());
            }
        }

        static void OnHotkey()
        {
            IntPtr fg = GetForegroundWindow();
            bool eligible = IsExplorerWindow(fg) && !ShouldPassThrough(fg) && !AnyModifierDown();
            if (eligible)
            {
                Log("hotkey: go up fg=" + ClassOf(fg) + " focus=" + FocusClass(fg) + " hwnd=" + fg.ToInt64());
                if (NavigateUpWithShell(fg))
                {
                    Log("navigated via Shell.Application");
                }
                else
                {
                    Log("shell navigation unavailable; falling back to Alt+Up");
                    SendAltUp();
                }
            }
            else
            {
                // Esc was intercepted while the state changed (focus lost, editor/menu opened, modifier pressed).
                // Temporarily unregister so the forwarded Esc is not captured by our own hotkey.
                if (_registered) { UnregisterHotKey(IntPtr.Zero, HOTKEY_ID); _registered = false; }
                Log("hotkey: forward esc fg=" + ClassOf(fg) + " focus=" + FocusClass(fg));
                SendEscape();
            }
        }

        // Ask the foreground Explorer window itself to open its parent folder.
        // This does not rely on injected keyboard input (which some security tools block).
        static bool NavigateUpWithShell(IntPtr foreground)
        {
            try
            {
                Type shellType = Type.GetTypeFromProgID("Shell.Application", false);
                if (shellType == null) return false;
                dynamic shell = Activator.CreateInstance(shellType);
                dynamic windows = shell.Windows();
                int count = windows.Count;
                for (int i = 0; i < count; i++)
                {
                    try
                    {
                        dynamic window = windows.Item(i);
                        if (window == null) continue;
                        IntPtr hwnd = new IntPtr(Convert.ToInt64(window.HWND));
                        if (hwnd != foreground) continue;
                        dynamic folder = window.Document.Folder;
                        if (folder == null) continue;
                        dynamic parent = folder.ParentFolder;
                        if (parent == null) continue;
                        string parentPath = (string)parent.Self.Path;
                        if (string.IsNullOrEmpty(parentPath)) continue;
                        window.Navigate2(parentPath);
                        return true;
                    }
                    catch
                    {
                        // Try the next top-level Explorer window.
                    }
                }
            }
            catch (Exception ex)
            {
                Log("shell navigation error: " + ex.GetType().Name + ": " + ex.Message);
            }
            return false;
        }

        static void SendAltUp()
        {
            // Alt+Up is Explorer's built-in "up one folder" shortcut.
            keybd_event((byte)VK_MENU, 0, 0, UIntPtr.Zero);
            Thread.Sleep(30);
            keybd_event((byte)VK_UP, 0, 0, UIntPtr.Zero);
            Thread.Sleep(60);
            keybd_event((byte)VK_UP, 0, KEYEVENTF_KEYUP, UIntPtr.Zero);
            Thread.Sleep(30);
            keybd_event((byte)VK_MENU, 0, KEYEVENTF_KEYUP, UIntPtr.Zero);
        }

        static void SendEscape()
        {
            keybd_event((byte)VK_ESCAPE, 0, 0, UIntPtr.Zero);
            Thread.Sleep(30);
            keybd_event((byte)VK_ESCAPE, 0, KEYEVENTF_KEYUP, UIntPtr.Zero);
        }
    }
}
