param([string]$Compiler = "$PSScriptRoot\..\target\release\rype.exe")
$ErrorActionPreference = 'Stop'

$project = Join-Path $PSScriptRoot '..\target\tests\scope'
[void](New-Item -ItemType Directory -Force -Path "$project\src")
$utf8 = [Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText("$project\RYPE.toml", @'
[RYPE]
Project = "ScopeTests"
Version = "0.1.0"
'@, $utf8)

$bad = 'publ func main( { scope { var int local = 1; } return local; })'
[IO.File]::WriteAllText("$project\src\main.ryp", $bad, $utf8)
$diagnostic = & $Compiler check $project 2>&1
if (!$LASTEXITCODE -or "$diagnostic" -notlike "*undefined variable 'local'*") {
    throw "Expected an out-of-scope binding diagnostic. Received $diagnostic"
}

[IO.File]::WriteAllText("$project\src\main.ryp", @'
struct Packet( {
    var string Text;
    var any Bytes;
})

var string Saved;

func Preserve(var &mut string label {
    glob Saved;
    scope {
        Saved = Func("cat", "glo", "bal");
        *label = Func("cat", "re", "f");
    }
})

func Produce( -> Packet {
    scope {
        var string text = Func("cat", "prefix", "data");
        scope {
            var any bytes = Func("alloc", 2);
            bytes[1] = 42;
            return Packet { Text: Func("slice", text, 6, 10), Bytes: bytes };
        }
    }
})

// Cross the inline frame limit and promote both a string and an array
// through every caller. Repeat after cleanup to exercise frame reuse.
func Decode(var int depth -> Packet {
    scope {
        if depth == 0 { return Func("Produce"); }
        return Func("Decode", depth - 1);
    }
})

publ func main( {
    glob Saved;
    var int round = 0;
    while round < 3 {
        scope {
            var Packet decoded = Func("Decode", 24);
            if decoded.Text != "data" or decoded.Bytes[1] != 42 { return "scope overflow"; }
        }
        round = round + 1;
    }
    var string label;
    var any outer = Func("table");
    var [string; 2] words;
    var [Packet; 2] packets;
    var Packet packet;
    var string kept;
    scope {
        Func("Preserve", &mut label);
        packet = Func("Produce");
        var any inner = Func("table");
        Func("put", inner, "self", inner);
        scope {
            kept = Func("cat", "out", "er");
            var [string; 2] strings = [Func("cat", "ab", "c"), kept];
            Func("copy", words, 0, strings, 0, 2);
            var [Packet; 2] tmp = [Func("Produce"), Func("Produce")];
            Func("copy", packets, 0, tmp, 0, 2);
            Func("put", outer, Func("cat", "ke", "y"), inner);
            Func("put", inner, "after", Func("cat", "up", "date"));
            packet.Text = Func("cat", packet.Text, "!");
        }
    }

    // Touch 256 MiB in total. Only one iteration should remain live.
    var int n = 0;
    scope {
        while true {
            scope {
                var any scratch = Func("alloc", 16384);
                Func("fill", scratch, 255);
                var Packet temporary = Func("Produce");
                var any table = Func("table");
                Func("put", table, Func("str", n), temporary);
                scope {
                    var any released = Func("alloc", 16);
                    Func("free", released);
                    var any reused = Func("alloc", 16);
                    if Func("len", released) != NILE { return "stale alias"; }
                    n = n + 1;
                    if n == 16384 { break; }
                    if n % 2 == 1 { continue; }
                }
            }
        }
    }

    var any nested = Func("lookup", outer, "key");
    var any bytes = packet.Bytes;
    if packets[0].Text != "data" or packets[1].Bytes[1] != 42 { return "record array"; }
    return Func("cat", Saved, " ", label, " ", packet.Text, bytes[1], " ", words[0],
                " ", words[1], " ", kept, " ", Func("lookup", Func("lookup", nested, "self"), "after"), " ", n);
})
'@, $utf8)

$exe = & $Compiler compile $project --name TestScopes --exclude Unused
if ($LASTEXITCODE) { throw 'Scope test compilation failed' }
$info = [Diagnostics.ProcessStartInfo]::new($exe)
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.RedirectStandardOutput = $true
$process = [Diagnostics.Process]::Start($info)
try {
    $peak = 0
    while (-not $process.WaitForExit(2)) {
        $process.Refresh()
        try { $peak = [Math]::Max([long]$peak, $process.PeakWorkingSet64) }
        catch [InvalidOperationException] { if (-not $process.HasExited) { throw } }
    }
    $result = $process.StandardOutput.ReadToEnd().Trim()
    if ($process.ExitCode -or $result -cne 'global ref data!42 abc outer outer update 16384') {
        throw "Scoped value did not survive correctly. Received '$result' (exit $($process.ExitCode))."
    }
    if ($peak -gt 64MB) { throw "Temporary memory appears retained. Peak working set reached $peak bytes." }
    "Scoped exits, retained values and 16,384 iterations passed. Sampled peak working set $peak bytes."
} finally {
    $process.Dispose()
}
