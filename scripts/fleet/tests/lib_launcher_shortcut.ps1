# Windows half of test_launcher_shortcut.sh. Every mode prints `key=value`
# lines for the suite to assert on.
#
#   ReadLink         the fields of a shortcut, the application id included
#   WriteLegacyLink  a shortcut of the shape that targets cmd.exe minimized, as
#                    the control that proves Watch can see a console window
#   RunByHand        a .cmd with no window and an empty stdin, as a user's own
#                    console would run it
#   Watch            opens a shortcut, or a program, through the shell and
#                    samples the windows of that start until it ends. This
#                    mode draws on screen.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('ReadLink', 'WriteLegacyLink', 'RunByHand', 'Watch')]
    [string]$Mode,
    [string]$Link = '',
    [string]$Script = '',
    # `NAME=value` pairs separated by `;`, set for the started program only.
    [string]$Environment = '',
    [double]$TimeoutSeconds = 60,
    # Watch: open the shortcut a second time this many seconds in. 0 = never.
    [double]$SecondStartAt = 0,
    # Watch: the process whose window means the start is up, and how long the
    # windows are counted from then on.
    [string]$UpProcess = '',
    [double]$UpSeconds = 5,
    # Watch: close the starter's notice as its user would once the starter's
    # own child has exited, and report whether the close went out within this
    # many milliseconds of the exit. 0 = never.
    [int]$CloseNoticeWithinMs = 0,
    # Watch: a folder for pictures of the notice, the failure message and the
    # up window, each rendered from the window itself so that nothing else on
    # the desktop is in it.
    [string]$CaptureFolder = ''
)
$ErrorActionPreference = 'Stop'

function Set-StartEnvironment([string]$pairs) {
    $previous = @{}
    foreach ($pair in ($pairs -split ';' | Where-Object { $_ })) {
        $name, $value = $pair -split '=', 2
        $previous[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $value)
    }
    return $previous
}

function Restore-StartEnvironment($previous) {
    foreach ($name in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name])
    }
}

if ($Mode -eq 'ReadLink') {
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($Link)
    "target=$($shortcut.TargetPath)"
    "arguments=$($shortcut.Arguments)"
    "working_directory=$($shortcut.WorkingDirectory)"
    "window_style=$($shortcut.WindowStyle)"
    "icon=$($shortcut.IconLocation)"
    # Read through the shell's own property system, not the installer's code.
    $folder = (New-Object -ComObject Shell.Application).Namespace((Split-Path $Link))
    $item = $folder.ParseName((Split-Path $Link -Leaf))
    "application_id=$($item.ExtendedProperty('System.AppUserModel.ID'))"
    exit 0
}

if ($Mode -eq 'WriteLegacyLink') {
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($Link)
    $shortcut.TargetPath = $env:ComSpec
    $shortcut.Arguments = '/d /s /c ""' + $Script + '""'
    $shortcut.WorkingDirectory = Split-Path $Script
    $shortcut.WindowStyle = 7
    $shortcut.IconLocation = "$env:SystemRoot\System32\shell32.dll,14"
    $shortcut.Save()
    exit 0
}

if ($Mode -eq 'RunByHand') {
    $info = New-Object Diagnostics.ProcessStartInfo $env:ComSpec, ('/d /s /c ""' + $Script + '""')
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardInput = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $previous = Set-StartEnvironment $Environment
    $process = [Diagnostics.Process]::Start($info)
    Restore-StartEnvironment $previous
    $process.StandardInput.Close()
    $errors = $process.StandardError.ReadToEndAsync()
    $output = $process.StandardOutput.ReadToEnd()
    $process.WaitForExit()
    $output
    $errors.Result
    "exit=$($process.ExitCode)"
    exit 0
}

if (-not [Environment]::UserInteractive) {
    'desktop=0'
    exit 0
}
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

namespace IrredenTest
{
    public static class Desktop
    {
        delegate bool WindowProc(IntPtr window, IntPtr parameter);

        [DllImport("user32.dll")]
        static extern bool EnumWindows(WindowProc callback, IntPtr parameter);
        [DllImport("user32.dll")]
        static extern bool EnumChildWindows(IntPtr parent, WindowProc callback, IntPtr parameter);
        [DllImport("user32.dll")]
        static extern bool IsWindowVisible(IntPtr window);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
        [DllImport("user32.dll")]
        static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern IntPtr SendMessageTimeout(
            IntPtr window, uint message, IntPtr capacity, StringBuilder text,
            uint flags, uint timeoutMs, out IntPtr result);
        [DllImport("user32.dll")]
        static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
        [DllImport("user32.dll")]
        static extern bool GetWindowRect(IntPtr window, out Rect rect);
        [DllImport("user32.dll")]
        static extern bool PrintWindow(IntPtr window, IntPtr context, uint flags);

        [StructLayout(LayoutKind.Sequential)]
        struct Rect
        {
            public int Left, Top, Right, Bottom;
        }

        const uint GetText = 0x000D;
        const uint CloseMessage = 0x0010;
        const uint SystemCommand = 0x0112;
        const int CloseCommand = 0xF060;
        const uint AbortIfHung = 0x0002;
        const uint RenderFullContent = 0x0002;

        // Sent, not read from the window structure: that is the only way to
        // get the text of another process's edit control.
        static string TextOf(IntPtr window)
        {
            StringBuilder text = new StringBuilder(8192);
            IntPtr result;
            SendMessageTimeout(
                window, GetText, (IntPtr)text.Capacity, text, AbortIfHung, 500, out result);
            return text.ToString();
        }

        // One `handle|process id|class|title` row per visible top-level window.
        public static List<string> VisibleWindows()
        {
            List<string> rows = new List<string>();
            EnumWindows(
                delegate(IntPtr window, IntPtr parameter)
                {
                    if (IsWindowVisible(window))
                    {
                        StringBuilder name = new StringBuilder(256);
                        GetClassName(window, name, name.Capacity);
                        uint id;
                        GetWindowThreadProcessId(window, out id);
                        rows.Add(window.ToInt64() + "|" + id + "|" + name + "|" + TextOf(window));
                    }
                    return true;
                },
                IntPtr.Zero);
            return rows;
        }

        // The title and the text of every control, as one line.
        public static string AllText(long handle)
        {
            IntPtr window = new IntPtr(handle);
            List<string> parts = new List<string>();
            parts.Add(TextOf(window));
            EnumChildWindows(
                window,
                delegate(IntPtr child, IntPtr parameter)
                {
                    if (IsWindowVisible(child))
                    {
                        parts.Add(TextOf(child));
                    }
                    return true;
                },
                IntPtr.Zero);
            return string.Join(" | ", parts.ToArray()).Replace("\r", "").Replace("\n", " / ");
        }

        public static void Close(long handle)
        {
            PostMessage(new IntPtr(handle), CloseMessage, IntPtr.Zero, IntPtr.Zero);
        }

        // What the close box and Alt+F4 send. A form reads this as its user
        // closing it, and a bare close message as the system doing so.
        public static void UserClose(long handle)
        {
            PostMessage(
                new IntPtr(handle), SystemCommand, new IntPtr(CloseCommand), IntPtr.Zero);
        }

        public static bool Capture(long handle, string path)
        {
            IntPtr window = new IntPtr(handle);
            Rect rect;
            if (!GetWindowRect(window, out rect) || rect.Right <= rect.Left || rect.Bottom <= rect.Top)
            {
                return false;
            }
            using (Bitmap image = new Bitmap(rect.Right - rect.Left, rect.Bottom - rect.Top))
            {
                using (Graphics graphics = Graphics.FromImage(image))
                {
                    IntPtr context = graphics.GetHdc();
                    bool drawn = PrintWindow(window, context, RenderFullContent);
                    graphics.ReleaseHdc(context);
                    if (!drawn)
                    {
                        return false;
                    }
                }
                image.Save(path, ImageFormat.Png);
            }
            return true;
        }
    }

    // Holds this process and everything it starts. A child is born into its
    // parent's job whatever becomes of the parent, so membership finds the
    // launcher even after an MSYS exec has left it with a parent that exited.
    // Closing the job ends whatever a case left running.
    public sealed class Job
    {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern IntPtr CreateJobObject(IntPtr attributes, string name);
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool SetInformationJobObject(IntPtr job, int kind, IntPtr info, int size);
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool QueryInformationJobObject(
            IntPtr job, int kind, IntPtr info, int size, IntPtr returned);
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
        [DllImport("kernel32.dll")]
        static extern IntPtr GetCurrentProcess();

        const int BasicProcessIdList = 3;
        const int ExtendedLimitInformation = 9;
        const int KillOnJobClose = 0x2000;
        const int MaxProcesses = 1024;
        readonly IntPtr m_job;

        public Job()
        {
            m_job = CreateJobObject(IntPtr.Zero, null);
            // JOBOBJECT_EXTENDED_LIMIT_INFORMATION: 144 bytes in a 64-bit
            // process, 112 in a 32-bit one, LimitFlags at offset 16 in both.
            int size = IntPtr.Size == 8 ? 144 : 112;
            IntPtr info = Marshal.AllocHGlobal(size);
            for (int i = 0; i < size; i += 4)
            {
                Marshal.WriteInt32(info, i, 0);
            }
            Marshal.WriteInt32(info, 16, KillOnJobClose);
            bool ready = m_job != IntPtr.Zero
                && SetInformationJobObject(m_job, ExtendedLimitInformation, info, size)
                && AssignProcessToJobObject(m_job, GetCurrentProcess());
            Marshal.FreeHGlobal(info);
            if (!ready)
            {
                throw new InvalidOperationException(
                    "no job object: error " + Marshal.GetLastWin32Error());
            }
        }

        public List<uint> ProcessIds()
        {
            List<uint> ids = new List<uint>();
            int size = 8 + IntPtr.Size * MaxProcesses;
            IntPtr info = Marshal.AllocHGlobal(size);
            Marshal.WriteInt32(info, 4, 0);
            QueryInformationJobObject(m_job, BasicProcessIdList, info, size, IntPtr.Zero);
            int count = Marshal.ReadInt32(info, 4);
            for (int i = 0; i < count; ++i)
            {
                ids.Add((uint)Marshal.ReadIntPtr(info, 8 + IntPtr.Size * i).ToInt64());
            }
            Marshal.FreeHGlobal(info);
            return ids;
        }
    }
}
'@

$consoleClasses = 'ConsoleWindowClass', 'CASCADIA_HOSTING_WINDOW_CLASS'
$job = New-Object IrredenTest.Job
$before = @{}
foreach ($row in [IrredenTest.Desktop]::VisibleWindows()) {
    $before[$row.Split('|')[0]] = $true
}
$previous = Set-StartEnvironment $Environment
$started = Start-Process -FilePath $Link -PassThru
$clock = [Diagnostics.Stopwatch]::StartNew()

function Save-Picture([string]$handle, [string]$label) {
    if (-not $CaptureFolder -or $captured.ContainsKey("$handle $label")) { return }
    $captured["$handle $label"] = $true
    $picture = Join-Path $CaptureFolder "$label.png"
    if ([IrredenTest.Desktop]::Capture([long]$handle, $picture)) { "capture=$picture" }
}

# The started program's own cmd.exe child, held by a handle so that its exit
# is read from the process and not from an id the system may hand out again.
function Find-Child {
    $filter = "ParentProcessId = $($started.Id) AND Name = 'cmd.exe'"
    foreach ($row in @(Get-CimInstance Win32_Process -Filter $filter)) {
        try {
            $process = [Diagnostics.Process]::GetProcessById([int]$row.ProcessId)
            $null = $process.Handle
            return $process
        } catch { }
    }
}

# One sample interval. With a close to post it ends at the child's exit: the
# exit falls after the last reading that found the child alive, so the time
# since that reading bounds how long after the exit the close goes out.
function Wait-Sample {
    if (-not ($child -and $notice) -or $drainClosed) {
        Start-Sleep -Milliseconds 100
        return
    }
    $until = $clock.ElapsedMilliseconds + 100
    while ($clock.ElapsedMilliseconds -lt $until) {
        $read = $clock.ElapsedMilliseconds
        if (-not $child.HasExited) {
            $script:childAliveMs = $read
            Start-Sleep -Milliseconds 10
            continue
        }
        [IrredenTest.Desktop]::UserClose([long]$notice)
        $within = $clock.ElapsedMilliseconds - $childAliveMs
        $script:drainClosed = $true
        'drain_close={0} t={1:n1} within_ms={2}' -f `
            [int]($within -le $CloseNoticeWithinMs), $clock.Elapsed.TotalSeconds, $within
        return
    }
}

$names = @{}
$seen = @{}
$texts = @{}
$closed = @{}
$captured = @{}
$consoles = 0
$secondStarted = $false
$child = $null
$childAliveMs = 0
$notice = ''
$drainClosed = $false
$upAt = -1.0
$upWindows = 0
$upOthers = 0
$upLeast = -1
$upSamples = 0
$upBoundary = $false
$ended = 0
while ($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
    Wait-Sample
    $now = $clock.Elapsed.TotalSeconds
    if ($SecondStartAt -gt 0 -and -not $secondStarted -and $now -ge $SecondStartAt) {
        Start-Process -FilePath $Link
        $secondStarted = $true
        'second_start=1'
    }
    $members = @{}
    foreach ($id in $job.ProcessIds()) {
        if ($id -ne $PID) { $members["$id"] = $true }
    }
    if ($CloseNoticeWithinMs -gt 0 -and -not $child -and $started) {
        $childAliveMs = $clock.ElapsedMilliseconds
        $child = Find-Child
    }
    $sampleWindows = 0
    $sampleOthers = 0
    $sampleUp = 0
    foreach ($row in [IrredenTest.Desktop]::VisibleWindows()) {
        $handle, $id, $class, $title = $row.Split('|', 4)
        if ($before.ContainsKey($handle)) { continue }
        $console = $consoleClasses -contains $class
        $member = $members.ContainsKey($id)
        if (-not ($console -or $member)) { continue }
        if (-not $names.ContainsKey($id)) {
            $names[$id] = try { (Get-Process -Id $id -ErrorAction Stop).ProcessName } catch { '?' }
        }
        $name = $names[$id]
        if (-not $seen.ContainsKey($handle)) {
            $seen[$handle] = $now
            if ($console) { $consoles++ }
            'window t={0:n1} process={1} class={2} console={3} member={4} title={5}' -f `
                $now, $name, $class, [int]$console, [int]$member, $title
        }
        if ($console) { continue }
        $sampleWindows++
        if ($UpProcess -and $name -ne $UpProcess) { $sampleOthers++ }
        if ($UpProcess -and $name -eq $UpProcess) {
            $sampleUp++
            if ($upAt -lt 0) {
                $upAt = $now
                'up t={0:n1}' -f $now
            }
            if ($now -ge $upAt + 2) { Save-Picture $handle 'up' }
        }
        if ($name -notlike 'Irreden*') { continue }
        $text = [IrredenTest.Desktop]::AllText([long]$handle)
        if ($texts[$handle] -ne $text) {
            $texts[$handle] = $text
            'text t={0:n1} {1}' -f $now, $text
        }
        if ($text -notlike '*Log: *') {
            $notice = $handle
            if ($now -ge $seen[$handle] + 1) { Save-Picture $handle 'notice' }
            continue
        }
        # A failure message waits for its reader; the case has read it.
        if (-not $closed[$handle]) {
            $closed[$handle] = $true
            Start-Sleep -Milliseconds 300
            Save-Picture $handle 'failure'
            [IrredenTest.Desktop]::Close([long]$handle)
        }
    }
    # The notice has one poll interval to leave once the launcher is up. Every
    # sample from then on counts, through the first one at or past the
    # boundary; a start that ends sooner never has that one.
    if ($upAt -ge 0 -and -not $upBoundary -and $now -ge $upAt + 1) {
        $upSamples++
        $upWindows = [Math]::Max($upWindows, $sampleWindows)
        $upOthers = [Math]::Max($upOthers, $sampleOthers)
        $upLeast = if ($upLeast -lt 0) { $sampleUp } else { [Math]::Min($upLeast, $sampleUp) }
        if ($now -ge $upAt + $UpSeconds) {
            $upBoundary = $true
            'up_boundary t={0:n1}' -f $now
        }
    }
    if ($members.Count -eq 0 -and $now -ge 1 -and ($SecondStartAt -le 0 -or $secondStarted)) {
        $ended = 1
        break
    }
}
Restore-StartEnvironment $previous
if ($started -and $started.HasExited) { "exit=$($started.ExitCode)" }
$starters = @($texts.Keys).Count
# Over the counted samples: up_windows is the most windows of the start in one
# of them, up_others the most that were not the up process's, and up_least the
# fewest that were.
"summary consoles=$consoles starter_windows=$starters up=$([int]($upAt -ge 0))" +
    " up_windows=$upWindows up_others=$upOthers up_least=$([Math]::Max($upLeast, 0))" +
    " up_samples=$upSamples up_boundary=$([int]$upBoundary) ended=$ended"
