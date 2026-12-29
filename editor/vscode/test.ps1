param([string]$Compiler = $env:RYPE_TEST_COMPILER)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
if (!$Compiler) { $Compiler = Join-Path $root 'target\release\rype.exe' }
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path

function Assert-EditorCheck([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function Read-VsixEntry([string]$Name) {
    $entry = $archive.GetEntry($Name)
    if (!$entry) { throw "Missing VSIX entry $Name" }
    $reader = [IO.StreamReader]::new($entry.Open())
    try { $reader.ReadToEnd() } finally { $reader.Dispose() }
}

function Assert-VsixBinary([string]$Name, [string]$Source) {
    $stream = $archive.GetEntry($Name).Open()
    try {
        Assert-EditorCheck ((Get-FileHash -InputStream $stream).Hash -eq
            (Get-FileHash -LiteralPath $Source).Hash) "Outdated VSIX binary $Name"
    } finally { $stream.Dispose() }
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$pkg = Get-Content -Raw -Encoding UTF8 -LiteralPath "$PSScriptRoot\package.json" | ConvertFrom-Json
$archive = [IO.Compression.ZipFile]::OpenRead("$PSScriptRoot\$($pkg.name)-$($pkg.version).vsix")
try {
    $assets = 'package.json', 'README.md', 'extension.js', 'project.js', 'symbols.js', 'diagnostics.js',
              'language-configuration.json', 'syntaxes/rype.tmLanguage.json', 'snippets/rype.json',
              'rype-icon-theme.json'
    foreach ($file in $assets) {
        $source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot $file))
        Assert-EditorCheck ((Read-VsixEntry "extension/$file") -ceq $source) "Outdated VSIX file $file"
    }
    $modules = 'src/gamepad/controller.ryp', 'src/vr/openxr.ryp'
    foreach ($module in $modules) {
        Assert-VsixBinary "extension/$module" "$root/$module"
    }
    Assert-EditorCheck ($archive.Entries.Count -eq ($assets.Count + $modules.Count + 5)) 'Unexpected VSIX contents'
    Assert-VsixBinary 'extension/bin/rype.exe' "$root\target\release\rype.exe"
    Assert-VsixBinary "extension/$($pkg.icon)" "$root\RYPE.png"
    [xml]$manifest = Read-VsixEntry 'extension.vsixmanifest'
    [xml]$types = Read-VsixEntry '[Content_Types].xml'
    $sourceType = $types.Types.Default | Where-Object Extension -eq 'ryp'
    Assert-EditorCheck ($sourceType.ContentType -ceq 'text/plain') 'Missing source file content type'
    $metadata = $manifest.PackageManifest.Metadata
    Assert-EditorCheck ($metadata.Identity.Id -ceq $pkg.name -and $metadata.Identity.Version -eq $pkg.version -and
        $metadata.Identity.Publisher -ceq $pkg.publisher) 'Package identity mismatch'
    Assert-EditorCheck ($pkg.license -eq 'Apache-2.0' -and $types.Types.Default.Extension -contains 'txt' -and
        (Read-VsixEntry $metadata.License) -ceq [IO.File]::ReadAllText("$root\LICENSE")) 'License mismatch'
    $iconAsset = $manifest.PackageManifest.Assets.Asset | Where-Object Type -eq 'Microsoft.VisualStudio.Services.Icons.Default'
    $png = $types.Types.Default | Where-Object Extension -eq 'png'
    Assert-EditorCheck ($metadata.Icon -ceq "extension/$($pkg.icon)" -and $iconAsset.Path -ceq $metadata.Icon -and
        $png.ContentType -ceq 'image/png') 'Incorrect VSIX icon metadata'
    $theme = Read-VsixEntry 'extension/rype-icon-theme.json' | ConvertFrom-Json
    Assert-EditorCheck ($pkg.contributes.iconThemes[0].path -ceq './rype-icon-theme.json' -and
        $theme.iconDefinitions.rype.iconPath -ceq "./$($pkg.icon)" -and $theme.fileNames.'RYPE.toml' -ceq 'rype' -and
        !$theme.fileExtensions.toml) 'RYPE manifest icon should match only RYPE.toml'
    foreach ($extension in 'ryp', 'ryb') {
        $language = $pkg.contributes.languages | Where-Object { $_.extensions -contains ".$extension" }
        Assert-EditorCheck ($language.icon.light -ceq "./$($pkg.icon)" -and $language.icon.dark -ceq "./$($pkg.icon)" -and
            $theme.fileExtensions.$extension -ceq 'rype') "Missing .$extension file icon"
    }
    Assert-EditorCheck ($pkg.main -eq './extension.js' -and $pkg.contributes.commands.command -contains 'rype.check' -and
        $pkg.contributes.commands[0].enablement -match 'isWorkspaceTrusted') 'Check command missing or unrestricted'
    $setting = $pkg.contributes.configuration.properties.'rype.diagnostics'
    Assert-EditorCheck ($setting.type -ceq 'string' -and $setting.default -ceq 'onType' -and
        $setting.enum.Count -eq 3 -and $setting.enum -ccontains 'onType' -and
        $setting.enum -ccontains 'onSave' -and $setting.enum -ccontains 'off') 'Invalid rype.diagnostics setting'

    $lang = $pkg.contributes.languages[0]
    $grammar = Read-VsixEntry 'extension/syntaxes/rype.tmLanguage.json' | ConvertFrom-Json
    $config = Read-VsixEntry 'extension/language-configuration.json' | ConvertFrom-Json
    $snippets = Read-VsixEntry 'extension/snippets/rype.json' | ConvertFrom-Json
    Assert-EditorCheck ($lang.id -eq 'rype' -and $lang.extensions -contains '.ryp' -and
        $grammar.scopeName -eq 'source.rype' -and $config.comments.lineComment -eq '//') 'Invalid RYPE language metadata'
    Assert-EditorCheck ($snippets.'Import a module'.prefix -eq 'using' -and
        $snippets.'Program entry point'.body[0] -cmatch 'publ func main' -and
        $snippets.'Public class'.prefix -eq 'class') 'Broken entry or class snippet'
    $prefixes = $snippets.PSObject.Properties.Value.prefix
    foreach ($prefix in 'const','struct','array','ref','mut','alloc','readBytes','writeBytes','native','parseDigits',
                        'typed','extern','enum','match','result','matchResult','scope','break','continue') {
        Assert-EditorCheck ($prefixes -ccontains $prefix) "Missing snippet for $prefix"
    }
    $builtin = $grammar.patterns | Where-Object { $_.captures.'4'.name -eq 'support.function.builtin.rype' }
    Assert-EditorCheck ($builtin.match -and 'Func("parseDigits"' -cmatch $builtin.match) 'Missing parseDigits highlighting'
    $native = $grammar.patterns | Where-Object name -eq 'meta.function.native.rype'
    Assert-EditorCheck ('publ native func Add' -cmatch $native.begin -and 'extern func Abs' -cmatch $native.begin -and
        $snippets.'Native function'.body[0] -cmatch '^publ native func .* -> i64 \{$') 'Broken native function declaration'
    foreach ($sample in 'ptr', 'buffer', 'string', 'i64', 'bool', '->', 'void') {
        $found = $native.patterns.match | Where-Object { [regex]::Match($sample, $_).Value -ceq $sample }
        Assert-EditorCheck ([bool]$found) "Native signature grammar did not match $sample"
    }
    $patterns = $grammar.patterns.match
    foreach ($sample in 'class Math', 'func ProcessEquation', 'Func("Math.ProcessEquation"', 'NILE', 'char1',
                       'struct Vector3', 'f32', 'i16', 'u64', 'bool', 'true', 'const', 'mut', '0xFF', '0b1011', '1.5e-3', '<<',
                       'enum Op', 'Op::Push', 'match', 'Result', '=>', '->', '?', 'scope', 'break', 'continue',
                       '// comment', 'using RYPE.Math::true;', 'using Demo.utils.Math::false;') {
        $found = $patterns | Where-Object { [regex]::Match($sample, $_).Value -ceq $sample }
        Assert-EditorCheck ([bool]$found) "Grammar did not match $sample"
    }
} finally {
    $archive.Dispose()
}

# Send unsaved buffers directly to the native checker. BinaryWriter emits
# little-endian integers. Both lengths count UTF-8 bytes, not characters.
function Assert-LiveCheck([Collections.IDictionary]$Buffers, [string]$File, [string]$Expected,
                          [int]$Line = 1, [string]$Token) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Compiler
    $start.Arguments = 'check "' + $app + '" --stdin'
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $start.StandardErrorEncoding = [Text.Encoding]::UTF8
    $process = [Diagnostics.Process]::Start($start)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $writer = [IO.BinaryWriter]::new($process.StandardInput.BaseStream)
        try {
            foreach ($buffer in $Buffers.GetEnumerator()) {
                $path = [Text.Encoding]::UTF8.GetBytes($buffer.Key)
                $text = [Text.Encoding]::UTF8.GetBytes($buffer.Value)
                $writer.Write([uint32]$path.Length)
                $writer.Write([uint32]$text.Length)
                $writer.Write($path)
                $writer.Write($text)
            }
        } finally { $writer.Dispose() } # EOF completes the request
        if (!$process.WaitForExit(15000)) {
            $process.Kill()
            throw 'Timed out waiting for live diagnostics'
        }
        $message = $stderr.Result
        Assert-EditorCheck (!$stdout.Result) "Unexpected check output $($stdout.Result)"
        if ($Expected) {
            $column = '[1-9]\d*'
            if ($Token) {
                $sourceLine = ([string]$Buffers[$File] -split '\r?\n')[$Line - 1]
                $prefix = $sourceLine.Substring(0, $sourceLine.IndexOf($Token, [StringComparison]::Ordinal))
                $column = 1 + [Text.Encoding]::UTF32.GetByteCount($prefix) / 4
            }
            $pattern = [regex]::Escape($File) + ':' + $Line + ':' + $column + ': error: ' + [regex]::Escape($Expected)
            Assert-EditorCheck ($process.ExitCode -ne 0 -and $message -match $pattern) "Expected $pattern, got $message"
        } else {
            Assert-EditorCheck ($process.ExitCode -eq 0 -and !$message) "Stale or unexpected diagnostics $message"
        }
    } finally { $process.Dispose() }
}

function Get-EditorFileState([string]$File) {
    (Get-FileHash -LiteralPath $File).Hash + '/' + [IO.File]::GetLastWriteTimeUtc($File).Ticks
}

# Exercise the same offline checker used by the extension. Only the explicit
# use command may restore the library or change the lock.
function Test-RestoredEditorProject {
    $target = (Resolve-Path -LiteralPath "$root\target").Path
    $name = 'editor-package-' + [guid]::NewGuid().ToString('N')
    $work = Join-Path $target $name
    $app = "$work\App"
    $file = "$app\src\main.ryp"
    $source = '../Numbers/target/package/Numbers-0.0.0.0.rypp'
    [void](New-Item -ItemType Directory -Path $work)
    try {
        & $Compiler new "$work\Numbers" --lib | Out-Null
        if ($LASTEXITCODE) { throw 'Cannot create editor library fixture' }
        & $Compiler package "$work\Numbers" | Out-Null
        if ($LASTEXITCODE) { throw 'Cannot package editor library fixture' }
        & $Compiler new $app | Out-Null
        if ($LASTEXITCODE) { throw 'Cannot create editor application fixture' }
        [IO.File]::AppendAllText("$app\RYPE.toml", @"

[dependencies]
Numbers = "$source"
"@)
        $call = 'using Numbers.lib::true; publ func main( { return Func("Add", 20, 22); })'
        Assert-LiveCheck @{ $file = $call } "$app\RYPE.toml" 'package missing or version changed' 7
        Assert-EditorCheck (!(Test-Path -LiteralPath "$app\target")) 'Live check restored a package'
        & $Compiler use $source $app | Out-Null
        if ($LASTEXITCODE) { throw 'Cannot restore editor library fixture' }
        $before = Get-EditorFileState "$app\RYPE.lock"
        Assert-LiveCheck @{ $file = $call }
        Assert-LiveCheck @{ $file = $call.Replace('true', 'false') } $file "unknown function 'Add'" -Token '"Add"'
        Assert-EditorCheck ((Get-EditorFileState "$app\RYPE.lock") -ceq $before) 'Live check modified the lock'
        $marker = "$app\target\packages\Numbers\.rype-source"
        [IO.File]::WriteAllText($marker, $source + [char]10)
        Assert-LiveCheck @{ $file = $call } "$app\RYPE.toml" 'package missing or version changed' 7
        Assert-EditorCheck ([IO.File]::ReadAllText($marker) -ceq ($source + [char]10)) 'Live check replaced a stale marker'
    } finally {
        $resolved = (Resolve-Path -LiteralPath $work).Path
        if ([IO.Path]::GetDirectoryName($resolved) -ne $target -or [IO.Path]::GetFileName($resolved) -ne $name) {
            throw "Unexpected editor test directory $resolved"
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

Test-RestoredEditorProject

$app = "$root\Examples"
$main = "$app\src\main.ryp"
$appManifest = "$app\RYPE.toml"
$dependency = "$root\integrations\example"
$lib = "$dependency\src\lib.ryp"
$libManifest = "$dependency\RYPE.toml"
$saved = @{}
foreach ($file in $main, "$app\src\Math.ryp", $appManifest, $lib, $libManifest) {
    $saved[$file] = Get-EditorFileState $file
}

Assert-LiveCheck @{ $main = "publ func main( {`r`n    return 42`r`n})" } $main "expected ';'" 3
$banana = [char]::ConvertFromUtf32(0x1F34C)
Assert-LiveCheck @{ $main = 'publ func main( { Func("print","' + $banana + '"); return MissingValue; })' } $main "undefined variable 'MissingValue'" -Token 'MissingValue'
Assert-LiveCheck @{ $main = 'publ func main( { return Func("MissingFunc"); })' } $main "unknown function 'MissingFunc'" -Token '"MissingFunc"'
Assert-LiveCheck @{ $main = 'publ func main( { return Func("len", Func("arg", 0), 1); })' } $main "'len' expects 1" -Token '"len"'
Assert-LiveCheck @{ $main = 'publ func main( { return Func("parseDigits", "0042", 0, 4); })' }
Assert-LiveCheck @{ $main = 'publ func main( { return Func("parseDigits", "42", 2); })' } $main "'parseDigits' expects 3" -Token '"parseDigits"'
Assert-LiveCheck @{ $main = 'using RYPE.NoFile::true; publ func main( { return 1; })' } $main "unknown or ambiguous import 'RYPE.NoFile'" -Token 'RYPE.NoFile'
$caller = 'publ func main( { return Func("Math.ProcessEquation", "6*7"); })'
Assert-LiveCheck @{ $main = $caller } $main 'missing import: using RYPE.Math::true;' -Token '"Math.ProcessEquation"'
Assert-LiveCheck @{ $main = 'using RYPE.Math::false; ' + $caller } $main "unknown function 'Math.ProcessEquation'" -Token '"Math.ProcessEquation"'
Assert-LiveCheck @{ $main = 'using RYPE.Math::true; ' + $caller }

# Live checks must report missing packages without attempting a restore.
foreach ($source in 'ghcr:example/preview@1.0.0', '../Preview.rypp') {
    $missing = @"
[RYPE]
Project = "Preview"
Version = "0.1.0"
[dependencies]
MissingEditorPackage = "$source"
"@
    Assert-LiveCheck @{ $appManifest = $missing } $appManifest 'package missing or version changed' 5
}

# The checker only resolves opted-in modules. No device or native library
# is needed to type-check calls in an unsaved editor buffer.
$devices = @'
using RYPE.gamepad.controller::true;
using RYPE.vr.openxr::true;
publ func main( {
    var bool ready = Func("Gamepad.Init");
    if ready { Func("Gamepad.Quit"); }
    return Func("XrValid", NILE);
})
'@
Assert-LiveCheck @{ $main = $devices } $main "unknown or ambiguous import 'RYPE.gamepad.controller'" -Token 'RYPE.gamepad.controller'
$deviceManifest = @'
[RYPE]
Project = "Preview"
Version = "0.1.0"
[dependencies]
Gamepad = "rype:gamepad"
VR = "rype:vr"
'@
Assert-LiveCheck @{ $main = $devices; $appManifest = $deviceManifest }
Assert-LiveCheck @{ $main = $devices.Replace('XrValid", NILE', 'XrValid"'); $appManifest = $deviceManifest } $main "'XrValid' expects 1" 6 '"XrValid"'
Assert-LiveCheck @{ $main = 'publ func main( { var [u8; 2] a = [0xff, 0b10]; var f32 n = 3.5; return n + a[1]; })' }
Assert-LiveCheck @{ $main = 'publ func main( { const u8 Name = 1; Name = 3; })' } $main 'cannot assign to a constant'
Assert-LiveCheck @{ $main = 'publ func main( { var [i16; 2] bad = [1]; })' } $main 'array literal length'
Assert-LiveCheck @{ $main = 'publ native func Read(var buffer b -> u8 { return b[0]; }) publ func main( { })' }
Assert-LiveCheck @{ $main = 'publ native func Bad(var any a -> i64 { return a; }) publ func main( { })' } $main "unsupported native type 'any'" -Token 'any'
Assert-LiveCheck @{ $main = 'extern func Read( -> u32) from "Missing.dll"; publ func main( { return Func("Read"); })' }
Assert-LiveCheck @{ $main = 'publ func main( -> int { if true { return 42; } })' } $main 'not every path returns int'
Assert-LiveCheck @{ $main = 'publ func main( { break; })' } $main 'break requires an enclosing while loop' -Token 'break'
Assert-LiveCheck @{ $main = 'enum Op( { A, B }) publ func main( { match Op::A { A => { } } })' } $main 'non-exhaustive match, missing B'
Assert-LiveCheck @{ $main = 'publ func main( { var int n = 1; var &mut int a = &mut n; return n; })' } $main 'binding is already mutably borrowed'
Assert-LiveCheck @{ $main = 'publ func main( { var Result<int,string> r = Ok(42); scope { match r { Ok(x) => { return x; } Err(e) => { return e; } } } })' }

# The dependency, its namespace and both ends of the call exist only in
# these four buffers. An error in the dependency must point at that file.
$live = [ordered]@{
    $main = "using Preview.lib::true; // $banana`n" + 'publ func main( { return Func("Unsaved", 20, 22); })'
    $appManifest = @'
[RYPE]
Project = "Live"
Version = "0.0.0.0"
[dependencies]
Preview = "../integrations/example"
'@
    $libManifest = @'
[RYPE]
Project = "Dependency"
Version = "0.0.0.0"
Namespace = "Preview"
Kind = "library"
'@
    $lib = "publ func Unsaved(var int a, b {`n    return a + Typo;`n})"
}
Assert-LiveCheck $live $lib "undefined variable 'Typo'" 2 'Typo'
$live[$lib] = $live[$lib].Replace('Typo', 'b')
Assert-LiveCheck $live

foreach ($file in $saved.Keys) {
    Assert-EditorCheck ((Get-EditorFileState $file) -ceq $saved[$file]) "Live check modified $file"
}
foreach ($project in $root, $app, $dependency, "$root\Bytecode") {
    & $Compiler check $project
    if ($LASTEXITCODE) { throw "RYPE check failed for $project" }
}
Write-Output 'VSIX, file icons, language metadata, live diagnostics and four saved project checks passed.'
