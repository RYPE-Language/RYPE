param([string] $Compiler = "$PSScriptRoot/../target/release/rype.exe")
$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$target = [IO.Directory]::CreateDirectory("$PSScriptRoot/../target").FullName
$testName = 'packages-' + [guid]::NewGuid().ToString('N')
$work = Join-Path $target $testName

function Invoke-PackageCompiler([string[]] $Arguments, [string] $ExpectedError) {
    $PSNativeCommandUseErrorActionPreference = $false
    # Windows PowerShell 5.1 treats redirected native stderr as an error record.
    # MSVC also reports the source filename on stderr on a successful build.
    $ErrorActionPreference = 'Continue'
    $output = & $Compiler @Arguments 2>&1
    if ($ExpectedError) {
        if (!$LASTEXITCODE -or "$output" -notlike "*$ExpectedError*") {
            throw "Expected '$ExpectedError' from rype $Arguments. Got $output"
        }
    } elseif ($LASTEXITCODE) {
        throw "rype $Arguments failed. $output"
    } elseif ($output) {
        @($output)[-1]
    }
}

function Test-PackageBuild([string[]] $Arguments, [string] $Version) {
    $path = Invoke-PackageCompiler $Arguments
    $expected = Join-Path $work "MyProject2\target\package\MyProject2-$Version.rypp"
    if (!$path -or ![IO.Path]::IsPathRooted($path) -or [IO.Path]::GetFullPath($path) -ne $expected -or
        !(Test-Path -LiteralPath $expected -PathType Leaf)) {
        throw "Expected a package at $expected, got '$path'."
    }
}

function Test-PackageUse {
    $app = "$work/UseApp"
    $manifest = "$app/RYPE.toml"
    $lock = "$app/RYPE.lock"
    $packages = "$app/target/packages"
    $wrapper = '../Wrapper package.rypp'
    $other = '../Other package.rypp'
    [void](Invoke-PackageCompiler @('new', 'UseApp'))
    [IO.File]::AppendAllText($manifest, @"

[dependencies]
Gamepad = "rype:gamepad"
Wrapper = "$wrapper"
Other = "$other"
Later = "../Later/target/package/Later-0.0.0.0.rypp"
"@)
    $original = (Get-FileHash -LiteralPath $manifest).Hash
    Invoke-PackageCompiler @('use') 'rype use'
    Invoke-PackageCompiler @('use', $wrapper, 'UseApp', 'extra') 'rype use'
    foreach ($wrong in @('Wrapper', 'Unknown', '../Wrapper packag.rypp', '../wrapper package.rypp', 'rype:vr')) {
        Invoke-PackageCompiler @('use', $wrong, 'UseApp') 'not declared'
    }
    [void](Invoke-PackageCompiler @('use', 'rype:gamepad', 'UseApp'))
    if ((Test-Path -LiteralPath $lock) -or (Test-Path -LiteralPath "$app/target")) {
        throw 'An invalid request or bundled module created package state.'
    }

    # Simulate an already cached public package so the entire graph stays offline.
    $archive = "$work/MyProject2/target/package/MyProject2-0.0.0.0.rypp"
    $digest = (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant()
    $source = 'ghcr:example/myproject2@0.0.0.0'
    $pin = @{ Source = $source; Project = 'MyProject2'; Version = '0.0.0.0'; SHA256 = $digest }
    $seed = @{ Format = 1; Packages = @{ MyProject2 = $pin } } | ConvertTo-Json -Depth 4
    [void](Invoke-PackageCompiler @('new', 'Wrapper', '--lib'))
    foreach ($dir in @($app, "$work/Wrapper")) {
        $cache = [IO.Directory]::CreateDirectory("$dir/target/packages/.cache").FullName
        Copy-Item -LiteralPath $archive -Destination "$cache/$digest.rypp"
        [IO.File]::WriteAllText("$dir/RYPE.lock", $seed)
    }
    [IO.File]::AppendAllText("$work/Wrapper/RYPE.toml", "`n[dependencies]`nMyProject2 = '$source'`n")
    [IO.File]::WriteAllText("$work/Wrapper/src/lib.ryp", @'
using MyProject2.Externals::true;
publ func Answer( { return Func("Add", 20, 22); })
'@)
    [IO.File]::WriteAllText("$app/src/main.ryp", @'
using Wrapper.lib::true;
publ func main( { return Func("Answer"); })
'@)
    foreach ($name in @('Other', 'Later')) {
        [void](Invoke-PackageCompiler @('new', $name, '--lib'))
        [IO.File]::WriteAllText("$work/$name/src/lib.ryp", "publ func Get$name( { return 1; })")
    }
    Copy-Item -LiteralPath (Invoke-PackageCompiler @('package', 'Wrapper')) -Destination "$app/$wrapper"
    Copy-Item -LiteralPath (Invoke-PackageCompiler @('package', 'Other')) -Destination "$app/$other"

    # Later does not exist yet. Neither use may try to restore it.
    [void](Invoke-PackageCompiler @('use', $wrapper, 'UseApp'))
    $before = ([IO.File]::ReadAllText($lock) | ConvertFrom-Json).Packages
    if ($before.Wrapper.Source -cne $wrapper -or $before.Other -or $before.Later -or
        !(Test-Path -LiteralPath "$packages/Wrapper/src/lib.ryp") -or
        !(Test-Path -LiteralPath "$packages/MyProject2/src/Externals.ryp") -or
        (Test-Path -LiteralPath "$packages/Other")) { throw 'use restored the wrong dependency graph.' }
    Push-Location -LiteralPath "$app/src"
    try { [void](Invoke-PackageCompiler @('use', $other)) } finally { Pop-Location }
    $after = ([IO.File]::ReadAllText($lock) | ConvertFrom-Json).Packages
    if ($after.Other.Source -cne $other -or !(Test-Path -LiteralPath "$packages/Other/src/lib.ryp") -or
        $after.Wrapper.SHA256 -cne $before.Wrapper.SHA256 -or $after.MyProject2.SHA256 -cne $digest -or
        $after.Later -or (Test-Path -LiteralPath "$packages/Later")) { throw 'use lost or changed existing pins.' }
    if ((Get-FileHash -LiteralPath $manifest).Hash -cne $original -or
        (Get-ChildItem -LiteralPath "$app/target" -Force | Where-Object Name -ne 'packages')) {
        throw 'use changed the manifest or emitted build outputs.'
    }

    [void](Invoke-PackageCompiler @('package', 'Later'))
    [void](Invoke-PackageCompiler @('fetch', 'UseApp'))
    [void](Invoke-PackageCompiler @('check', 'UseApp'))
    $exe = Invoke-PackageCompiler @('compile', 'UseApp')
    if (!(Test-Path -LiteralPath $exe -PathType Leaf) -or (& $exe) -ne '42') {
        throw 'Normal builds failed after selective restore.'
    }
    'Selective use, bundled modules, offline transitive dependencies and lock preservation passed.'
}

[void](New-Item -ItemType Directory -Path $work)
Push-Location -LiteralPath $work
try {
    $library = "$work/MyProject2"
    $app = "$work/App"
    $lock = "$app/RYPE.lock"
    $restored = "$app/target/packages/MyProject2/src/Externals.ryp"
    [void](Invoke-PackageCompiler @('new', 'MyProject2', '--lib'))
    Rename-Item -LiteralPath "$library/src/lib.ryp" -NewName 'Externals.ryp'
    Test-PackageBuild @('compile', 'MyProject2', '--package') '0.0.0.0'
    Test-PackageBuild @('package', 'MyProject2') '0.0.0.0'
    Invoke-PackageCompiler @('compile', 'MyProject2', '--debug', '--package') 'native build options'
    Invoke-PackageCompiler @('compile', 'MyProject2', '--package', '--lib') 'only a project directory'
    Test-PackageUse

    [void](Invoke-PackageCompiler @('new', 'App'))
    Invoke-PackageCompiler @('package', 'App') 'cannot define main'
    [IO.File]::AppendAllText("$app/RYPE.toml", @'

[dependencies]
MyProject2 = "../MyProject2/target/package/MyProject2-0.0.0.0.rypp"
'@)
    [IO.File]::WriteAllText("$app/src/main.ryp", @'
using MyProject2.Externals::true;

publ func main( {
    return Func("Add", 20, 22);
})
'@)

    # Editor checks must leave the project alone, even when restoration is possible.
    Invoke-PackageCompiler @('check', 'App') 'rype fetch'
    if ((Test-Path -LiteralPath $lock) -or (Test-Path -LiteralPath "$app/target")) {
        throw 'Checking an unrestored project wrote a lock or build files.'
    }
    $output = Invoke-PackageCompiler @('run', 'App')
    if ($output -ne '42' -or !(Test-Path -LiteralPath $restored -PathType Leaf)) {
        throw "Automatic restore failed. Expected 42, got '$output'."
    }
    $original = [IO.File]::ReadAllText($lock)
    if (!$original.Contains('MyProject2')) { throw 'Missing MyProject2 lock entry.' }
    [void](Invoke-PackageCompiler @('fetch', 'App'))
    [void](Invoke-PackageCompiler @('check', 'App'))
    if ([IO.File]::ReadAllText($lock) -cne $original) { throw 'Repeat fetch changed the lock.' }

    # A changed version must replace the previous sources before the next build.
    $manifest = [IO.File]::ReadAllText("$library/RYPE.toml")
    [IO.File]::WriteAllText("$library/RYPE.toml", $manifest.Replace('Version = "0.0.0.0"', 'Version = "1.0.0"'))
    $source = [IO.File]::ReadAllText("$library/src/Externals.ryp").Replace('return a + b;', 'return a + b + 1;')
    [IO.File]::WriteAllText("$library/src/Externals.ryp", $source)
    Test-PackageBuild @('package', 'MyProject2') '1.0.0'
    $consumer = [IO.File]::ReadAllText("$app/RYPE.toml")
    [IO.File]::WriteAllText("$app/RYPE.toml", $consumer.Replace('0.0.0.0.rypp', '1.0.0.rypp'))
    Invoke-PackageCompiler @('check', 'App') 'rype fetch'
    if ([IO.File]::ReadAllText($lock) -cne $original) { throw 'Check changed the previous lock.' }
    [void](Invoke-PackageCompiler @('fetch', 'App'))
    [void](Invoke-PackageCompiler @('check', 'App'))
    if ([IO.File]::ReadAllText($lock) -ceq $original -or [IO.File]::ReadAllText($restored) -cne $source) {
        throw 'Fetch did not replace both the lock and package sources.'
    }
    $output = Invoke-PackageCompiler @('run', 'App', '--exclude', 'Unused')
    if ($output -ne '43') { throw "Expected 43 after updating the package, got '$output'." }
    'Package builds, automatic restore, offline checks, explicit fetch and version updates passed.'
} finally {
    Pop-Location
    $resolved = (Resolve-Path -LiteralPath $work).Path
    if ([IO.Path]::GetDirectoryName($resolved) -ne $target -or [IO.Path]::GetFileName($resolved) -ne $testName) {
        throw "Unexpected test directory $resolved"
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
