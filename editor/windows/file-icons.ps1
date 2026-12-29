<#
.SYNOPSIS
    Install RYPE source and bytecode icons in Explorer for the current user.
.DESCRIPTION
    Run again after changing RYPE.png. Use -Uninstall to remove the icons.
    Leaves default apps, custom icons and other TOML files alone.
#>
param([switch]$Uninstall)

$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT') { throw 'Explorer file icons require Windows.' }
$icon = Join-Path $env:LOCALAPPDATA 'RYPE\icons\RYPE.ico'

. "$PSScriptRoot\RypeIcon.ps1"

if (!$Uninstall) {
    New-RypeIcon (Resolve-Path -LiteralPath "$PSScriptRoot\..\..\RYPE.png").Path $icon
}

function Remove-RypeIconValues([string]$Path, [string[]]$Names) {
    $item = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($Path, $true)
    if (!$item) { return }
    try {
        if ($item.GetValue($Names[0]) -ne $icon) { return }
        foreach ($name in $Names) { $item.DeleteValue($name, $false) }
        $empty = !$item.ValueCount -and !$item.SubKeyCount
    } finally { $item.Dispose() }
    if ($empty) { [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey($Path) }
}

# Windows may prefer the extension's dedicated auto-generated class.
# Never write to a shared application class or a shell command.
foreach ($extension in '.ryp', '.ryb') {
    $autoClass = $extension.TrimStart('.') + '_auto_file'
    $classes = @($extension)
    if ($Uninstall -or [Microsoft.Win32.Registry]::GetValue("HKEY_CLASSES_ROOT\$extension", '', $null) -eq $autoClass) {
        $classes += $autoClass
    }
    foreach ($class in $classes) {
        $path = "Software\Classes\$class\DefaultIcon"
        $current = [Microsoft.Win32.Registry]::GetValue("HKEY_CURRENT_USER\$path", '', $null)
        if ($Uninstall) {
            Remove-RypeIconValues $path @('')
        } elseif ($current -and $current -ne $icon) {
            Write-Warning "Keeping the existing custom icon for $class."
        } else {
            [Microsoft.Win32.Registry]::SetValue("HKEY_CURRENT_USER\$path", '', $icon)
        }
    }

    # An explicit Windows app choice can override DefaultIcon. Label the existing
    # file-specific Open With entry so users can select it without switching editors.
    $app = "Software\Classes\$autoClass\Application"
    if ($Uninstall) {
        Remove-RypeIconValues $app @('ApplicationIcon', 'ApplicationName')
    } elseif ($classes -contains $autoClass -and !(Test-Path -LiteralPath "Registry::HKEY_CLASSES_ROOT\$autoClass\Application")) {
        $command = [Microsoft.Win32.Registry]::GetValue("HKEY_CLASSES_ROOT\$autoClass\shell\open\command", '', $null)
        if ($command -match '^"([a-z]:\\[^"]+\.exe)"' -and (Test-Path -LiteralPath $Matches[1] -PathType Leaf)) {
            $editor = [Diagnostics.FileVersionInfo]::GetVersionInfo($Matches[1]).ProductName
            if ($editor) {
                [Microsoft.Win32.Registry]::SetValue("HKEY_CURRENT_USER\$app", 'ApplicationIcon', $icon)
                [Microsoft.Win32.Registry]::SetValue("HKEY_CURRENT_USER\$app", 'ApplicationName', "RYPE ($editor)")
                Write-Output "If Explorer keeps the old $extension icon, choose Open with > Choose another app > RYPE ($editor) > Always."
            }
        }
    }
}
if ($Uninstall -and (Test-Path -LiteralPath $icon)) { Remove-Item -LiteralPath $icon }

if (!('Rype.IconShell' -as [type])) {
    Add-Type -Namespace Rype -Name IconShell -MemberDefinition @'
        [System.Runtime.InteropServices.DllImport("shell32.dll")]
        public static extern void SHChangeNotify(int id, uint flags, IntPtr a, IntPtr b);
'@
}
[Rype.IconShell]::SHChangeNotify(0x08000000, 0, [IntPtr]::Zero, [IntPtr]::Zero)
