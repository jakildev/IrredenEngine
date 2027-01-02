// The Start menu shortcut's target: a windowed program that runs a checkout's
// Irreden.cmd with no console, shows a notice while nothing else is on screen,
// and reports a failed start in a window of its own.
//
// install-shortcut.ps1 compiles this file with the .NET Framework's csc, which
// accepts C# 5 and nothing newer.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("Irreden")]
[assembly: AssemblyProduct("Irreden")]

static class Native
{
    public delegate bool EnumWindowsProc(IntPtr window, IntPtr parameter);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    public static extern int SetCurrentProcessExplicitAppUserModelID(string applicationId);
    [DllImport("user32.dll")]
    public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr parameter);
    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")]
    public static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")]
    public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")]
    public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")]
    public static extern bool AllowSetForegroundWindow(int processId);
    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr CreateJobObject(IntPtr attributes, string name);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool QueryInformationJobObject(
        IntPtr job, int kind, IntPtr info, int size, IntPtr returned);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [DllImport("kernel32.dll")]
    public static extern IntPtr GetCurrentProcess();

    public const int AnyProcess = -1;
    public const int Restore = 9;
    public const int BasicProcessIdList = 3;
}

// Every process of a start, however it was spawned: the starter joins the job
// before it starts anything, and a child is born into its parent's job. A walk
// of parent ids would lose the launcher, because an MSYS exec leaves the new
// process with a parent that has already exited.
//
// The job sets no limit. One that allowed breakaway would lose the launcher
// too: the MSYS runtime starts its children outside any job that lets them go.
sealed class StartJob
{
    const int MaxProcesses = 1024;
    readonly IntPtr m_job;

    public StartJob()
    {
        m_job = Native.CreateJobObject(IntPtr.Zero, null);
        if (m_job == IntPtr.Zero)
        {
            Error = Marshal.GetLastWin32Error();
            return;
        }
        Joined = Native.AssignProcessToJobObject(m_job, Native.GetCurrentProcess());
        Error = Joined ? 0 : Marshal.GetLastWin32Error();
    }

    public bool Joined { get; private set; }
    public int Error { get; private set; }

    public HashSet<uint> ProcessIds()
    {
        HashSet<uint> ids = new HashSet<uint>();
        int size = 8 + IntPtr.Size * MaxProcesses;
        IntPtr info = Marshal.AllocHGlobal(size);
        // A job past MaxProcesses reports failure and still fills the list,
        // so the count written into the buffer is what is read.
        Marshal.WriteInt32(info, 4, 0);
        Native.QueryInformationJobObject(m_job, Native.BasicProcessIdList, info, size, IntPtr.Zero);
        int count = Marshal.ReadInt32(info, 4);
        for (int i = 0; i < count; ++i)
        {
            ids.Add((uint)Marshal.ReadIntPtr(info, 8 + IntPtr.Size * i).ToInt64());
        }
        Marshal.FreeHGlobal(info);
        return ids;
    }
}

sealed class StartLog : IDisposable
{
    const int RecentLines = 15;
    const long MaxBytes = 8 * 1024 * 1024;
    // The build colors its output even when it writes to a pipe.
    static readonly Regex s_color = new Regex("\u001B\\[[0-9;?]*[ -/]*[@-~]");
    readonly object m_lock = new object();
    readonly Queue<string> m_recent = new Queue<string>();
    StreamWriter m_writer;
    long m_bytes;

    public StartLog(string path)
    {
        Path = path;
        Open();
    }

    public string Path { get; private set; }
    public string Newest { get; private set; }

    void Open()
    {
        FileStream stream = new FileStream(
            Path, FileMode.Create, FileAccess.Write, FileShare.ReadWrite | FileShare.Delete);
        m_writer = new StreamWriter(stream, new UTF8Encoding(false));
        m_writer.AutoFlush = true;
        m_bytes = 0;
    }

    // A launcher session can print for hours, so the file starts over at
    // MaxBytes and the newest lines stay in memory for the failure message.
    public void Add(string line)
    {
        line = s_color.Replace(line, "");
        lock (m_lock)
        {
            if (m_bytes > MaxBytes)
            {
                m_writer.Dispose();
                Open();
            }
            m_writer.WriteLine(line);
            m_bytes += line.Length + 2;
            if (line.Trim().Length == 0)
            {
                return;
            }
            Newest = line.Trim();
            m_recent.Enqueue(line);
            if (m_recent.Count > RecentLines)
            {
                m_recent.Dequeue();
            }
        }
    }

    public string Tail()
    {
        lock (m_lock)
        {
            return string.Join(Environment.NewLine, m_recent.ToArray());
        }
    }

    public void Dispose()
    {
        lock (m_lock)
        {
            m_writer.Dispose();
        }
    }
}

sealed class StarterForm : Form
{
    // Form.Close and a click on the window's close box reach OnFormClosing
    // with the same reason, so the state says which of them may end the
    // starter: while the result is Pending a close only hides the notice.
    enum Result
    {
        Pending,
        Finished,
        Failed
    }

    const int PollMs = 200;
    const int NoticeDelayMs = 2000;
    const int DrainMs = 600;

    readonly string m_root;
    readonly StartLog m_log;
    readonly StartJob m_job;
    readonly EventWaitHandle m_showRequest;
    readonly Label m_headline = new Label();
    readonly Label m_status = new Label();
    readonly TextBox m_details = new TextBox();
    readonly Button m_openLog = new Button();
    readonly Button m_close = new Button();
    readonly System.Windows.Forms.Timer m_timer = new System.Windows.Forms.Timer();
    readonly Stopwatch m_sinceWindow = Stopwatch.StartNew();
    readonly Stopwatch m_sinceExit = new Stopwatch();
    Process m_child;
    Result m_result = Result.Pending;
    bool m_dismissed;

    public int ExitCode { get; private set; }

    public StarterForm(string root, StartLog log, StartJob job, EventWaitHandle showRequest)
    {
        m_root = root;
        m_log = log;
        m_job = job;
        m_showRequest = showRequest;

        Text = "Irreden";
        Icon = System.Drawing.Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(520, 84);
        Font = SystemFonts.MessageBoxFont;

        m_headline.SetBounds(16, 14, 488, 22);
        m_headline.Text = "Starting Irreden";
        m_headline.Font = new Font(Font, FontStyle.Bold);
        m_status.SetBounds(16, 42, 488, 22);
        m_status.AutoEllipsis = true;
        m_details.SetBounds(16, 42, 488, 230);
        m_details.Multiline = true;
        m_details.ReadOnly = true;
        m_details.ScrollBars = ScrollBars.Vertical;
        m_details.Visible = false;
        m_openLog.SetBounds(312, 284, 92, 28);
        m_openLog.Text = "Open log";
        m_openLog.Visible = false;
        m_openLog.Click += delegate { Process.Start("notepad.exe", "\"" + m_log.Path + "\""); };
        m_close.SetBounds(412, 284, 92, 28);
        m_close.Text = "Close";
        m_close.Visible = false;
        m_close.Click += delegate { Close(); };
        Controls.AddRange(new Control[] { m_headline, m_status, m_details, m_openLog, m_close });

        m_timer.Interval = PollMs;
        m_timer.Tick += delegate { Poll(); };
    }

    // The window stays hidden until Poll decides the start needs one.
    protected override void SetVisibleCore(bool value)
    {
        if (!IsHandleCreated)
        {
            CreateHandle();
            Begin();
            value = m_result == Result.Failed;
        }
        base.SetVisibleCore(value);
    }

    void Begin()
    {
        // The timer outlives a failure: a second start still has to bring the
        // message forward.
        m_timer.Start();
        m_log.Add("Irreden start " + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + ": " + m_root);
        string script = System.IO.Path.Combine(m_root, "Irreden.cmd");
        if (m_root.Length == 0 || !File.Exists(script))
        {
            Fail(
                "This shortcut points to a checkout that is no longer there:",
                m_root.Length == 0 ? "(no checkout given)" : m_root,
                "",
                "Run Irreden.cmd --install from the checkout to point the shortcut at it.");
            return;
        }
        ProcessStartInfo info = new ProcessStartInfo(
            Environment.GetEnvironmentVariable("ComSpec"), "/d /s /c \"\"" + script + "\"\"");
        info.WorkingDirectory = m_root;
        info.UseShellExecute = false;
        // CREATE_NO_WINDOW: the console programs below share one console that
        // has no window. A detached start would give each its own window.
        info.CreateNoWindow = true;
        info.RedirectStandardInput = true;
        info.RedirectStandardOutput = true;
        info.RedirectStandardError = true;
        info.StandardOutputEncoding = Encoding.UTF8;
        info.StandardErrorEncoding = Encoding.UTF8;
        info.EnvironmentVariables["IRREDEN_NO_PAUSE"] = "1";
        m_child = new Process();
        m_child.StartInfo = info;
        DataReceivedEventHandler record = delegate(object sender, DataReceivedEventArgs e)
        {
            if (e.Data != null)
            {
                m_log.Add(e.Data);
            }
        };
        m_child.OutputDataReceived += record;
        m_child.ErrorDataReceived += record;
        try
        {
            m_child.Start();
        }
        catch (Exception error)
        {
            m_child = null;
            Fail("Irreden.cmd did not start:", error.Message);
            return;
        }
        m_child.StandardInput.Close();
        m_child.BeginOutputReadLine();
        m_child.BeginErrorReadLine();
    }

    void Poll()
    {
        bool showRequested = m_showRequest.WaitOne(0);
        if (m_result == Result.Failed)
        {
            if (showRequested)
            {
                BringForward(Handle);
            }
            return;
        }
        if (m_child.HasExited)
        {
            // The readers deliver the last lines after the exit is visible.
            if (!m_sinceExit.IsRunning)
            {
                m_sinceExit.Start();
            }
            if (m_sinceExit.ElapsedMilliseconds < DrainMs)
            {
                return;
            }
            if (m_child.ExitCode == 0)
            {
                m_timer.Stop();
                m_result = Result.Finished;
                Close();
                return;
            }
            Fail("Irreden stopped with exit code " + m_child.ExitCode + ".", "", m_log.Tail());
            Show();
            Activate();
            return;
        }
        IntPtr other = OtherWindow();
        if (other != IntPtr.Zero)
        {
            // A notice in front gives that place to the window that replaces
            // it. The launcher cannot take it: only the foreground process may.
            if (Visible && Native.GetForegroundWindow() == Handle)
            {
                Native.SetForegroundWindow(other);
            }
            m_sinceWindow.Restart();
            m_dismissed = false;
            Hide();
        }
        else if (m_job.Joined && !m_dismissed && m_sinceWindow.ElapsedMilliseconds >= NoticeDelayMs)
        {
            m_status.Text = m_log.Newest ?? "";
            Show();
        }
        if (showRequested)
        {
            BringForward(other != IntPtr.Zero ? other : Handle);
        }
    }

    // The first visible top-level window of another process of this start:
    // the launcher's, or that of a creation it handed off to.
    IntPtr OtherWindow()
    {
        if (!m_job.Joined)
        {
            return IntPtr.Zero;
        }
        HashSet<uint> ids = m_job.ProcessIds();
        ids.Remove((uint)Process.GetCurrentProcess().Id);
        IntPtr found = IntPtr.Zero;
        Native.EnumWindows(
            delegate(IntPtr window, IntPtr parameter)
            {
                uint id;
                Native.GetWindowThreadProcessId(window, out id);
                if (!Native.IsWindowVisible(window) || !ids.Contains(id))
                {
                    return true;
                }
                found = window;
                return false;
            },
            IntPtr.Zero);
        return found;
    }

    void BringForward(IntPtr window)
    {
        if (window == Handle)
        {
            m_dismissed = false;
            Show();
        }
        if (Native.IsIconic(window))
        {
            Native.ShowWindow(window, Native.Restore);
        }
        Native.SetForegroundWindow(window);
    }

    void Fail(params string[] lines)
    {
        m_result = Result.Failed;
        ExitCode = m_child != null ? m_child.ExitCode : 1;
        m_log.Add(lines[0]);
        m_headline.Text = "Irreden could not start";
        m_status.Visible = false;
        m_details.Text = string.Join(Environment.NewLine, lines)
            + Environment.NewLine + Environment.NewLine + "Log: " + m_log.Path;
        m_details.Visible = true;
        m_openLog.Visible = true;
        m_close.Visible = true;
        ClientSize = new Size(520, 324);
        m_close.Select();
    }

    // Closing the notice hides it. The start goes on, and the window comes
    // back for the next wait or for a failure. That holds after the child has
    // exited too: its result is handled one drain later, and a close let
    // through in between would end the starter with a failure unreported.
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (m_result == Result.Pending && e.CloseReason == CloseReason.UserClosing)
        {
            e.Cancel = true;
            m_dismissed = true;
            Hide();
        }
        base.OnFormClosing(e);
    }
}

static class Starter
{
    const string ApplicationId = "dev.jakil.irreden.launcher";

    // One value per checkout, whatever the spelling of its path.
    static string CheckoutKey(string root)
    {
        using (SHA1 sha = SHA1.Create())
        {
            byte[] hash = sha.ComputeHash(Encoding.UTF8.GetBytes(root.ToLowerInvariant()));
            return BitConverter.ToString(hash, 0, 4).Replace("-", "").ToLowerInvariant();
        }
    }

    [STAThread]
    static int Main(string[] arguments)
    {
        // The taskbar groups by this id, and it has to be set before any window exists.
        Native.SetCurrentProcessExplicitAppUserModelID(ApplicationId);
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);

        string root = arguments.Length > 0 ? arguments[0].Trim().TrimEnd('\\', '/') : "";
        if (root.Length > 0)
        {
            root = Path.GetFullPath(root);
        }
        string key = CheckoutKey(root);
        using (EventWaitHandle showRequest = new EventWaitHandle(
                   false, EventResetMode.AutoReset, "Local\\Irreden.Show." + key))
        {
            bool first;
            using (Mutex running = new Mutex(true, "Local\\Irreden.Start." + key, out first))
            {
                if (!first)
                {
                    // The live starter may take the foreground on this start's behalf.
                    Native.AllowSetForegroundWindow(Native.AnyProcess);
                    showRequest.Set();
                    return 0;
                }
                StartJob job = new StartJob();
                string folder = Path.GetDirectoryName(Application.ExecutablePath);
                using (StartLog log = new StartLog(Path.Combine(folder, "start-" + key + ".log")))
                {
                    if (!job.Joined)
                    {
                        log.Add("No job object (error " + job.Error + "): the start notice is off.");
                    }
                    StarterForm form = new StarterForm(root, log, job, showRequest);
                    Application.Run(form);
                    return form.ExitCode;
                }
            }
        }
    }
}
