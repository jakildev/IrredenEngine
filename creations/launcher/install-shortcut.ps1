# Compiles the windowed starter into the install folder and writes the Start
# menu shortcut that runs it for this checkout. Both folders are parameters so
# that a test installs into scratch folders and never into the user's own.
param(
    [string]$ProgramsFolder = [Environment]::GetFolderPath('Programs'),
    [string]$InstallFolder = (Join-Path $env:LOCALAPPDATA 'Irreden')
)
$ErrorActionPreference = 'Stop'
# The id the starter sets for itself and the launcher reads from its config.
$applicationId = 'dev.jakil.irreden.launcher'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path

$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (-not (Test-Path $compiler)) {
    $compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe'
}
if (-not (Test-Path $compiler)) {
    throw 'The .NET Framework 4 compiler (csc.exe) is missing; Windows 10 and 11 include it.'
}

New-Item -ItemType Directory -Force -Path $ProgramsFolder, $InstallFolder | Out-Null
$icon = Join-Path $InstallFolder 'irreden.ico'
Copy-Item (Join-Path $PSScriptRoot 'irreden.ico') $icon -Force

$starter = Join-Path $InstallFolder 'Irreden.exe'
$built = "$starter.new"
& $compiler /nologo /target:winexe /optimize+ "/win32icon:$icon" "/out:$built" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll (Join-Path $PSScriptRoot 'windows-starter.cs')
if ($LASTEXITCODE -ne 0) {
    throw "csc.exe failed with exit code $LASTEXITCODE."
}
# Windows refuses to overwrite or delete a running program but lets it be
# renamed, so a starter that is in use moves aside and goes at a later install.
Get-ChildItem $InstallFolder -Filter 'Irreden.exe.old-*' |
    Remove-Item -Force -ErrorAction SilentlyContinue
if (Test-Path $starter) {
    try {
        Remove-Item $starter -Force
    } catch {
        Rename-Item $starter "Irreden.exe.old-$([DateTime]::UtcNow.Ticks)"
    }
}
Move-Item $built $starter

$link = Join-Path $ProgramsFolder 'Irreden.lnk'
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
$shortcut.TargetPath = $starter
$shortcut.Arguments = '"' + $root + '"'
# The install folder outlives a moved checkout, so the starter can still report it.
$shortcut.WorkingDirectory = $InstallFolder
$shortcut.WindowStyle = 1
$shortcut.Description = 'Browse, build and run Irreden creations'
$shortcut.IconLocation = "$icon,0"
$shortcut.Save()

# WScript.Shell cannot write a shortcut's property store, which is where the
# taskbar reads the application id.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

namespace Irreden
{
    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    public struct PropertyKey
    {
        public Guid Format;
        public uint Id;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct PropertyValue
    {
        public ushort Type;
        public ushort Reserved1;
        public ushort Reserved2;
        public ushort Reserved3;
        public IntPtr Pointer;
        public IntPtr Padding;
    }

    [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"),
     InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IPropertyStore
    {
        void GetCount(out uint count);
        void GetAt(uint index, out PropertyKey key);
        void GetValue(ref PropertyKey key, out PropertyValue value);
        void SetValue(ref PropertyKey key, ref PropertyValue value);
        void Commit();
    }

    public static class ShortcutIdentity
    {
        const int ReadWrite = 2;
        const ushort WideString = 31;

        [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
        static extern void SHGetPropertyStoreFromParsingName(
            string path, IntPtr context, int flags, ref Guid iid, out IPropertyStore store);

        [DllImport("ole32.dll")]
        static extern int PropVariantClear(ref PropertyValue value);

        public static void Set(string link, string applicationId)
        {
            Guid iid = typeof(IPropertyStore).GUID;
            IPropertyStore store;
            SHGetPropertyStoreFromParsingName(link, IntPtr.Zero, ReadWrite, ref iid, out store);
            PropertyKey key = new PropertyKey();
            key.Format = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3");
            key.Id = 5;
            PropertyValue value = new PropertyValue();
            value.Type = WideString;
            value.Pointer = Marshal.StringToCoTaskMemUni(applicationId);
            try
            {
                store.SetValue(ref key, ref value);
                store.Commit();
            }
            finally
            {
                PropVariantClear(ref value);
                Marshal.ReleaseComObject(store);
            }
        }
    }
}
'@
[Irreden.ShortcutIdentity]::Set($link, $applicationId)

Write-Output "Installed $link for $root."
Write-Output 'To put Irreden on the taskbar: unpin any earlier Irreden entry, search Start for'
Write-Output 'Irreden, right-click it and choose Pin to taskbar, then start it from the pin.'
