# Use the real installer engine, with its environment and uninstall keys
# redirected beneath a disposable registry key. Never run setup as a GUI.
param([string]$Setup = "$PSScriptRoot\..\..\target\installers\RYPE-Setup-windows-x86_64.exe")

$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -ne 'Desktop' -or ![Environment]::Is64BitProcess) {
    if (![Environment]::Is64BitOperatingSystem) { throw 'The setup test requires Windows x64.' }
    $system = if ([Environment]::Is64BitProcess) { 'System32' } else { 'Sysnative' }
    & "$env:SystemRoot\$system\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -File $PSCommandPath -Setup $Setup
    if ($LASTEXITCODE) { throw 'The Windows PowerShell setup test failed.' }
    return
}

# This block runs in a separate terminal under the scratch directory. Exercise
# the command exactly as a user would, including a build without SDL.
$terminal = {
    $ErrorActionPreference = 'Stop'
    $exe = (Get-Command rype -CommandType Application).Source
    if ($exe -ne "$env:RYPE_TEST_BIN\rype.exe") { throw "Unexpected compiler on PATH: $exe" }
    $version = & rype --version
    if ($LASTEXITCODE -or $version -notmatch '^RYPE .+ \(windows-x86_64\)$') { throw "Unexpected version: $version" }
    $version
    $project = Join-Path (Get-Location).Path 'Controller App'
    & rype new $project
    if ($LASTEXITCODE) { throw 'rype new failed' }
    & rype check $project
    if ($LASTEXITCODE) { throw 'rype check failed' }
    $hello = & rype run $project
    if ($LASTEXITCODE -or @($hello)[-1] -cne 'Hello, RYPE!') { throw "First run failed. $hello" }
    $out = "$project\target\release"
    if (Test-Path -LiteralPath "$out\SDL3.dll") { throw 'A plain program unexpectedly bundled SDL3.' }

    [IO.File]::AppendAllText("$project\RYPE.toml", [Environment]::NewLine + @'
[dependencies]
Gamepad = "rype:gamepad"
'@)
    [IO.File]::WriteAllText("$project\src\main.ryp", @'
using RYPE.gamepad.controller::true;
publ func main( {
    if not Func("Gamepad.Init") { return "SDL3 unavailable"; }
    Func("Gamepad.Update");
    Func("Gamepad.Quit");
    return "gamepad ready";
})
'@)
    & rype check $project
    if ($LASTEXITCODE) { throw 'Gamepad import check failed' }
    $result = & rype run $project --exclude Unused
    if ($LASTEXITCODE -or @($result)[-1] -cne 'gamepad ready') { throw "Gamepad run failed. $result" }
    foreach ($file in 'SDL3.dll', 'SDL3-LICENSE.txt') {
        $packaged = Get-FileHash -LiteralPath "$env:RYPE_TEST_BIN\..\runtime\$file"
        if ((Get-FileHash -LiteralPath "$out\$file").Hash -ne $packaged.Hash) { throw "Runtime mismatch for $file" }
    }
    # Compile only after replacing the runtime. Never execute the sentinel.
    [IO.File]::WriteAllText("$out\SDL3.dll", 'owned by application')
    & rype compile $project --name Rebuilt --exclude Unused
    if ($LASTEXITCODE -or [IO.File]::ReadAllText("$out\SDL3.dll") -cne 'owned by application') {
        throw 'Rebuilding failed or replaced the project-provided SDL3.dll.'
    }
}

function Test-NewTerminal([string]$WorkingDirectory, [string]$PathValue, [string]$Bin) {
    [IO.File]::WriteAllText("$WorkingDirectory\terminal.ps1", $terminal.ToString())
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = "$PSHOME\powershell.exe"
    $start.WorkingDirectory = $WorkingDirectory
    $start.Arguments = '-NoProfile -NonInteractive -File .\terminal.ps1'
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($key in @($start.EnvironmentVariables.Keys)) {
        if ($key -match '^(INCLUDE$|LIB$|LIBPATH$|_?CL_?$|_?LINK_?$|VSCMD|VSINSTALL|VCINSTALL|VCTOOLS|WindowsSdk|UCRT|RYPE_)') {
            $start.EnvironmentVariables.Remove($key)
        }
    }
    $start.EnvironmentVariables['Path'] = [Environment]::ExpandEnvironmentVariables($PathValue)
    $start.EnvironmentVariables['RYPE_TEST_BIN'] = $Bin
    $child = [Diagnostics.Process]::Start($start)
    try {
        $output = $child.StandardOutput.ReadToEndAsync()
        $errors = $child.StandardError.ReadToEndAsync()
        if (!$child.WaitForExit(120000)) { $child.Kill(); throw 'Terminal test timed out.' }
        if ($child.ExitCode) { throw ($output.Result + $errors.Result) }
        $output.Result.Trim()
    } finally { $child.Dispose() }
}

function Read-TestPath([Microsoft.Win32.RegistryKey]$Key) {
    if ($Key.GetValueKind('Path') -ne [Microsoft.Win32.RegistryValueKind]::ExpandString) {
        throw 'Setup changed the PATH registry type.'
    }
    $Key.GetValue('Path', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
}

$assembly = [Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $Setup).Path)
$engine = $assembly.GetType('Installer', $true)
$base = [IO.Directory]::CreateDirectory("$PSScriptRoot\..\..\target\install-test").FullName
$id = [Guid]::NewGuid().ToString('N')
$work = (New-Item -ItemType Directory -Path (Join-Path $base $id)).FullName
$root = "$work\Installed RYPE"
$bin = "$root\bin"
$virtual = "Software\RypeSetup-test-$id"
$uninstall = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\RYPE'
$account = $environment = $null
try {
    $account = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($virtual)
    $environment = $account.CreateSubKey('Environment')
    $initial = '%SystemRoot%\System32;C:\Unrelated tools'
    $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
    $environment.SetValue('Path', $initial, $kind)
    $installer = [Activator]::CreateInstance($engine, [object[]]@($root, $account, $false))
    $installer.Install($null)
    $path = Read-TestPath $environment
    if ($path -cne "$initial;$bin") { throw "Unexpected PATH after setup: $path" }
    $registration = $account.OpenSubKey($uninstall)
    if (!$registration) { throw 'Uninstall registration missing.' }
    try {
        if (!$registration.GetValue('UninstallString')) { throw 'Uninstall command missing.' }
    } finally { $registration.Dispose() }

    # Recreate the engine to exercise ownership across separate setup runs.
    $installer = [Activator]::CreateInstance($engine, [object[]]@($root, $account, $false))
    $installer.Install($null)
    if ((Read-TestPath $environment) -cne $path) { throw 'Reinstall changed PATH.' }
    Test-NewTerminal $work $path $bin
    & "$PSScriptRoot\..\..\tests\packages.ps1" -Compiler "$bin\rype.exe"

    [IO.File]::WriteAllText("$root\keep.txt", 'user file')
    $extra = ';C:\Added Later'
    $environment.SetValue('Path', $path + $extra, $kind)
    $installer = [Activator]::CreateInstance($engine, [object[]]@($root, $account, $false))
    $installer.Remove($null)
    if ((Read-TestPath $environment) -cne ($initial + $extra)) { throw 'Uninstall lost other PATH entries.' }
    if ($account.OpenSubKey($uninstall)) { throw 'Uninstall registration remains.' }
    if (Test-Path -LiteralPath "$bin\rype.exe") { throw 'Uninstalled compiler remains.' }
    if (Test-Path -LiteralPath "$bin\rype-package.exe") { throw 'Uninstalled package tool remains.' }
    if ([IO.File]::ReadAllText("$root\keep.txt") -cne 'user file' -or
        ![IO.File]::Exists("$work\Controller App\src\main.ryp") -or
        [IO.File]::ReadAllText("$work\Controller App\target\release\SDL3.dll") -cne 'owned by application') {
        throw 'Uninstall disturbed user files.'
    }

    # A matching, manually configured PATH entry belongs to the user.
    $other = "$work\Second Install"
    $existing = $initial + ';"' + $other + '\BIN\"' + $extra
    $environment.SetValue('Path', $existing, $kind)
    $installer = [Activator]::CreateInstance($engine, [object[]]@($other, $account, $false))
    $installer.Install($null)
    if ((Read-TestPath $environment) -cne $existing) { throw 'Setup duplicated an existing PATH entry.' }
    $installer.Remove($null)
    if ((Read-TestPath $environment) -cne $existing) { throw 'Uninstall removed a user-owned PATH entry.' }
    'Windows x64 setup, reinstall, fresh terminal, controller app and uninstall passed.'
} finally {
    if ($environment) { $environment.Dispose() }
    if ($account) {
        $account.Dispose()
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($virtual, $false)
    }
    $scratch = Get-Item -LiteralPath $work -Force
    if ($scratch.Parent.FullName -eq $base -and $scratch.Name -ceq $id -and
        !($scratch.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $scratch.FullName -Recurse -Force
    }
}
