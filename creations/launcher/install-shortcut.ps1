$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$programs = [Environment]::GetFolderPath('Programs')
$path = Join-Path $programs 'Irreden.lnk'
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($path)
# Use an executable target so the Start menu offers Pin to taskbar.
$shortcut.TargetPath = $env:ComSpec
$shortcut.Arguments = '/d /s /c ""' + (Join-Path $root 'Irreden.cmd') + '""'
$shortcut.WorkingDirectory = $root
$shortcut.WindowStyle = 7
$shortcut.Description = 'Browse, build and run Irreden creations'
$shortcut.IconLocation = "$env:SystemRoot\System32\shell32.dll,14"
$shortcut.Save()
Write-Output "Installed $path. Search Start for Irreden, right-click and choose Pin to taskbar."
