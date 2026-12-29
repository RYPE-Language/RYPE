param(
    [string]$Compiler = "$PSScriptRoot\..\..\target\release\rype.exe",
    [switch]$Time,
    [switch]$WithWSL
)

$ErrorActionPreference = 'Stop'
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
$saved = @($env:PATH, $env:INCLUDE, $env:LIB)
& $Compiler emit-c $PSScriptRoot --name Probe --lib --exclude Unused | Out-Null
if ($LASTEXITCODE) { throw 'Reader compilation failed' }

# Comparing two fresh values of the reader's own enum must not change how its
# other functions store variants. Keep both builds separate from timed input.
function New-IdentityProbe {
    $source = [IO.File]::ReadAllText("$PSScriptRoot/src/probe.ryp") + @'

publ native func CompareOps(var i64 n -> i64 {
    var Op a = Op::Push(n);
    var Op b = Op::Push(n);
    if a == b { return 1; }
    return 0;
})

// These calls share a caller but only exchange scalar results.
publ native func Both(var buffer bytes -> i64 {
    if Func("CompareOps", 42) != 0 { return -3; }
    return Func("Checked", bytes);
})
'@
    foreach ($mode in 'identity-all','identity-kept') {
        $project = "$PSScriptRoot/target/$mode"
        [void](New-Item -ItemType Directory -Force -Path "$project/src")
        Copy-Item -LiteralPath "$PSScriptRoot/RYPE.toml" -Destination $project
        [IO.File]::WriteAllText("$project/src/probe.ryp", $source)
        $flags = @()
        if ($mode -eq 'identity-kept') { $flags = @('--exclude','Unused') }
        & $Compiler emit-c $project --name Probe --lib @flags | Out-Null
        if ($LASTEXITCODE) { throw "$mode compilation failed" }
    }

    # A live export verifies that pruning has not removed the comparison.
    # The regular host resets allocation counters before measuring each reader.
    [IO.File]::WriteAllText("$PSScriptRoot/target/check-identity.c", @'
#define main run_readers
#include "../host.c"
#undef main
int main(void) {
    int64_t equal = -1;
    if (rype_native_CompareOps(42, &equal) != RYPE_NATIVE_OK || equal != 0) {
        fputs("Distinct Op::Push values should have different identities.\n", stderr);
        return 3;
    }
    return run_readers();
}
'@)
}

function Test-Reader([string]$Platform) {
    # Time the original library separately from the instrumented build.
    $modes = @('heap','identity-all','identity-kept')
    if ($Time) { $modes += 'host' }
    foreach ($mode in $modes) {
        $include = 'target/release'
        if ($mode -eq 'host') {
            $inputs = @('host.c','target/release/Probe.c')
        } elseif ($mode -eq 'heap') {
            $inputs = @('-DCOUNT_HEAP','host.c','count.c')
        } else {
            $include = "target/$mode/target/release"
            $inputs = @('-DCOUNT_HEAP','target/check-identity.c','count.c')
        }
        if ($Platform -eq 'win') {
            & cl.exe /nologo /std:c17 /O2 /utf-8 /DRYPE_STATIC /I..\..\bootstrap "/I$include" @inputs /Fotarget\objects\ "/Fetarget\$mode.exe"
            if ($LASTEXITCODE) { throw 'MSVC build failed' }
            $rows = & ".\target\$mode.exe"
        } else {
            & wsl.exe --exec gcc -std=gnu17 -O3 -DRYPE_STATIC -I../../bootstrap "-I$include" @inputs -o "target/$mode-linux" -lm
            if ($LASTEXITCODE) { throw 'GCC build failed' }
            $rows = & wsl.exe --exec "./target/$mode-linux"
        }
        if ($LASTEXITCODE) { throw "$Platform $mode failed" }
        $rows | Set-Content -Encoding ascii -LiteralPath "target\$mode-$Platform.csv"
        $results = @($rows | ConvertFrom-Csv)
        if ($mode -ne 'host') {
            if ($results.Count -ne 7) { throw 'Missing allocation results' }
            foreach ($row in $results) {
                if ($row.allocations -ne '0' -or $row.remaining_bytes -ne '0') {
                    throw "$Platform $mode $($row.mode) requested $($row.allocations) heap allocations and retained $($row.remaining_bytes) bytes."
                }
            }
            "$Platform $mode passed all 7 readers without heap requests."
        } else {
            if ($results.Count -ne 147) { throw 'Missing timing results' }
            $results | Group-Object mode | ForEach-Object {
                $sorted = @($_.Group | ForEach-Object { [double]$_.ns_per_opcode } | Sort-Object)
                [pscustomobject]@{ Platform = $Platform; Reader = $_.Name; MedianNs = $sorted[10] }
            }
        }
    }
}

Push-Location -LiteralPath $PSScriptRoot
try {
    [void](New-Item -ItemType Directory -Force -Path 'target\objects')
    New-IdentityProbe
    if (Test-Path -LiteralPath "$root\target\msvc.env") {
        foreach ($line in Get-Content -Encoding UTF8 -LiteralPath "$root\target\msvc.env") {
            if ($line -match '^(PATH|INCLUDE|LIB)=(.*)$') {
                [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
            }
        }
    }
    Test-Reader 'win'
    if ($WithWSL) { Test-Reader 'linux' }
} finally {
    $env:PATH, $env:INCLUDE, $env:LIB = $saved
    Pop-Location
}
