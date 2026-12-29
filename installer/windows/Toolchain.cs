using System;
using System.Diagnostics;
using System.IO;
using System.Text;

// Configure the compiler on the destination machine. Only RYPE's child
// compiler process gets these directories, never the user's global PATH.
internal static class Toolchain
{
    private static readonly string Programs =
        Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86);

    // The installer itself can run under emulation. Select the target from
    // the staged compiler, not the installer process or an inherited VS shell.
    private static string Architecture(string executable)
    {
        using (var reader = new BinaryReader(File.OpenRead(executable)))
        {
            reader.BaseStream.Position = 0x3c;
            reader.BaseStream.Position = reader.ReadUInt32();
            if (reader.ReadUInt32() == 0x4550)
            {
                switch (reader.ReadUInt16())
                {
                    case 0x8664: return "x64";
                    case 0xaa64: return "arm64";
                }
            }
        }
        throw new InvalidOperationException("The packaged compiler is not a Windows x64 or ARM64 executable.");
    }

    private static string FindTools(string arch, out string host)
    {
        string vswhere = Path.Combine(Programs, @"Microsoft Visual Studio\Installer\vswhere.exe");
        if (File.Exists(vswhere))
        {
            // VS 2019 16.8 introduced the /std:c17 mode used by RYPE.
            var start = new ProcessStartInfo(vswhere,
                "-products * -version [16.8,) -prerelease -sort -utf8 -property installationPath")
            {
                UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, StandardOutputEncoding = Encoding.UTF8
            };
            using (var process = Process.Start(start))
            {
                var output = process.StandardOutput.ReadToEndAsync();
                if (!process.WaitForExit(30000))
                {
                    process.Kill();
                    throw new InvalidOperationException("Visual Studio discovery timed out. Close Visual Studio Installer and try again.");
                }
                foreach (string vs in output.Result.Split(new[] {'\r','\n'}, StringSplitOptions.RemoveEmptyEntries))
                {
                    string version = Path.Combine(vs, @"VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt");
                    if (!File.Exists(version)) continue;
                    string tools = Path.Combine(vs, @"VC\Tools\MSVC", File.ReadAllText(version).Trim());
                    if (!File.Exists(Path.Combine(tools, @"include\vcruntime.h")) ||
                        !File.Exists(Path.Combine(tools, "lib", arch, "libcmt.lib"))) continue;
                    // An ARM64 target can also be built using the x64-hosted cross tools.
                    foreach (string candidate in arch == "arm64" ? new[] {"arm64", "x64"} : new[] {"x64"})
                    {
                        string bin = Path.Combine(tools, "bin", "Host" + candidate, arch);
                        if (!File.Exists(Path.Combine(bin, "cl.exe")) || !File.Exists(Path.Combine(bin, "link.exe"))) continue;
                        host = candidate;
                        return tools;
                    }
                }
            }
        }
        throw new InvalidOperationException("Install Visual Studio Build Tools 2019 (16.8) or newer with Desktop development with C++, MSVC " +
            arch + " tools and a Windows 10 or 11 SDK, then run setup again.");
    }

    private static string FindSdk(string arch, string host, out string version)
    {
        string[] roots = { Path.Combine(Programs, @"Windows Kits\10"), Environment.GetEnvironmentVariable("WindowsSdkDir") };
        foreach (string root in roots)
        {
            if (String.IsNullOrWhiteSpace(root) || !Path.IsPathRooted(root)) continue;
            string include = Path.Combine(root, "Include");
            if (!Directory.Exists(include)) continue;
            Version best = null;
            foreach (string dir in Directory.GetDirectories(include, "10.*"))
            {
                string name = Path.GetFileName(dir);
                Version v;
                if (!Version.TryParse(name, out v) || (best != null && v <= best)) continue;
                string lib = Path.Combine(root, "Lib", name);
                if (File.Exists(Path.Combine(dir, @"um\windows.h")) &&
                    File.Exists(Path.Combine(dir, @"shared\windef.h")) &&
                    File.Exists(Path.Combine(dir, @"ucrt\stdio.h")) &&
                    File.Exists(Path.Combine(lib, "um", arch, "kernel32.lib")) &&
                    File.Exists(Path.Combine(lib, "ucrt", arch, "libucrt.lib")) &&
                    File.Exists(Path.Combine(root, "bin", name, host, "rc.exe"))) best = v;
            }
            if (best == null) continue;
            version = best.ToString();
            return root;
        }
        throw new InvalidOperationException("Install a Windows 10 or 11 SDK with " + arch +
            " libraries in Visual Studio Installer. For a custom SDK location, set WindowsSdkDir and run setup again.");
    }

    internal static void Configure(string installRoot)
    {
        string arch = Architecture(Path.Combine(installRoot, @"bin\rype.exe"));
        string host, version;
        string tools = FindTools(arch, out host);
        string sdk = FindSdk(arch, host, out version);
        string bin = Path.Combine(tools, "bin", "Host" + host);
        string include = Path.Combine(sdk, "Include", version);
        string lib = Path.Combine(sdk, "Lib", version);
        string path = Path.Combine(bin, arch);
        if (host != arch) path += ";" + Path.Combine(bin, host);
        string[] lines = {
            "PATH=" + String.Join(";", path, Path.Combine(sdk, "bin", version, host), Environment.SystemDirectory),
            "INCLUDE=" + String.Join(";", Path.Combine(tools, "include"), Path.Combine(include, "ucrt"),
                Path.Combine(include, "shared"), Path.Combine(include, "um")),
            "LIB=" + String.Join(";", Path.Combine(tools, "lib", arch), Path.Combine(lib, "ucrt", arch),
                Path.Combine(lib, "um", arch))
        };
        string target = Directory.CreateDirectory(Path.Combine(installRoot, "target")).FullName;
        File.WriteAllLines(Path.Combine(target, "msvc.env"), lines, new UTF8Encoding(false));
    }
}
