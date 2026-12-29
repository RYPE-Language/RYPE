using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Reflection;
using System.Text;
using System.Collections.Generic;
using Microsoft.Win32;

// The registry root is injected so the packaged installer can be exercised
// with an isolated account key and an empty installation directory.
public sealed class Installer
{
    const string Entry = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\RYPE";
    const string Marker = ".rype-install";
    const string Signature = "RYPE Windows per-user installation v1";
    const string Setup = "RYPE Setup.exe";
    readonly string root, bin;
    readonly RegistryKey account;
    readonly bool broadcast;
    readonly Assembly assembly = typeof(Installer).Assembly;

    public Installer(string root, RegistryKey account, bool broadcast)
    {
        this.root = Path.GetFullPath(root).TrimEnd('\\');
        this.bin = Path.Combine(this.root, "bin");
        this.account = account;
        this.broadcast = broadcast;
    }

    public bool Installed
    {
        get {
            string file = Path.Combine(root, Marker);
            return File.Exists(file) && File.ReadAllText(file) == Signature;
        }
    }

    static void Report(Action<string> progress, string message)
    {
        if (progress != null) progress(message);
    }

    // Only traverse ordinary folders. Never write through a junction that
    // redirects part of an existing installation to another directory.
    static string Destination(string folder, string relative)
    {
        string file = Path.GetFullPath(Path.Combine(folder, relative));
        if (!file.StartsWith(folder + "\\", StringComparison.OrdinalIgnoreCase))
            throw new IOException("Unexpected package path.");
        for (string p = file; p.Length >= folder.Length; p = Path.GetDirectoryName(p))
        {
            if ((File.Exists(p) || Directory.Exists(p)) && (File.GetAttributes(p) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Setup cannot use a linked file or folder at " + p);
            if (p.Length == folder.Length) break;
        }
        return file;
    }

    static void Run(string compiler, string directory, string args, string expected)
    {
        var start = new ProcessStartInfo(compiler, args) {
            WorkingDirectory = directory, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8
        };
        using (Process child = Process.Start(start))
        {
            var output = child.StandardOutput.ReadToEndAsync();
            var error = child.StandardError.ReadToEndAsync();
            if (!child.WaitForExit(90000))
            {
                child.Kill();
                throw new TimeoutException("The test build timed out. Check your Visual Studio C++ installation.");
            }
            if (child.ExitCode != 0 || !output.Result.TrimEnd().EndsWith(expected, StringComparison.Ordinal))
            {
                string details = (error.Result + "\n" + output.Result).Trim();
                if (details.Length > 700) details = details.Substring(details.Length - 700);
                throw new InvalidOperationException("RYPE could not complete its test build.\n" + details);
            }
        }
    }

    static void Verify(string stage)
    {
        string compiler = Path.Combine(stage, @"bin\rype.exe");
        string project = Directory.CreateDirectory(Path.Combine(stage, "verify")).FullName;
        Directory.CreateDirectory(Path.Combine(project, "src"));
        File.WriteAllText(Path.Combine(project, "RYPE.toml"),
            "[RYPE]\nProject = \"SetupCheck\"\nVersion = \"1\"\n[dependencies]\nGamepad = \"rype:gamepad\"\n");
        File.WriteAllText(Path.Combine(project, @"src\main.ryp"),
            "using RYPE.gamepad.controller::true;\n" +
            "publ func main( {\n" +
            "    var bool ready = Func(\"Gamepad.Init\");\n" +
            "    if ready is NILE { return \"SDL3 unavailable\"; }\n" +
            "    if ready { Func(\"Gamepad.Update\"); Func(\"Gamepad.Quit\"); }\n" +
            "    return 20 + 22;\n})\n");
        Run(compiler, project, "check", "");
        Run(compiler, project, "run --exclude Unused --name SetupCheck", "42");
        if (!File.Exists(Path.Combine(project, @"target\release\SDL3.dll")))
            throw new IOException("The gamepad runtime was not copied to the test program.");
    }

    List<string> Payload(string stage, bool remove)
    {
        var files = new List<string>();
        using (var zip = new ZipArchive(assembly.GetManifestResourceStream("payload.zip"), ZipArchiveMode.Read))
        {
            foreach (var entry in zip.Entries)
            {
                if (entry.Name.Length == 0) continue;
                string name = entry.FullName.Replace('/', '\\');
                string path = Destination(stage, name);
                files.Add(name);
                if (remove) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                using (var from = entry.Open())
                using (var to = new FileStream(path, FileMode.CreateNew, FileAccess.Write))
                    from.CopyTo(to);
            }
        }
        files.Add(@"target\msvc.env");
        files.Add(Setup);
        files.Add(Marker);
        if (!remove)
        {
            File.Copy(assembly.Location, Path.Combine(stage, Setup));
            File.WriteAllText(Path.Combine(stage, Marker), Signature);
        }
        return files;
    }

    static void RemoveEmptyParents(string file, string root)
    {
        for (string dir = Path.GetDirectoryName(file); dir.Length >= root.Length; dir = Path.GetDirectoryName(dir))
        {
            if (!Directory.Exists(dir)) continue;
            try { Directory.Delete(dir, false); } catch (IOException) { break; } catch (UnauthorizedAccessException) { break; }
        }
    }

    void Register(bool remove, bool repair)
    {
        string setup = Path.Combine(root, Setup);
        bool owned = false;
        using (var old = account.OpenSubKey(Entry))
        {
            if (old != null) {
                if (!String.Equals(old.GetValue("InstallLocation") as string, root, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidOperationException("A different installation of RYPE is registered. Remove it before continuing.");
                owned = repair && Object.Equals(old.GetValue("PathAdded"), 1);
            }
        }
        using (var environment = account.CreateSubKey("Environment"))
        {
            if (remove)
            {
                bool removed = owned && UserPath.Remove(environment, bin);
                try { account.DeleteSubKey(Entry, false); }
                catch { if (removed) UserPath.Add(environment, bin); throw; }
                return;
            }
            bool added = UserPath.Add(environment, bin);
            try
            {
                using (var info = account.CreateSubKey(Entry))
                {
                    info.SetValue("InstallLocation", root);
                    info.SetValue("PathAdded", owned || added ? 1 : 0);
                    info.SetValue("DisplayName", "RYPE");
                    info.SetValue("DisplayVersion", assembly.GetName().Version.ToString());
                    info.SetValue("DisplayIcon", "\"" + setup + "\",0");
                    info.SetValue("UninstallString", "\"" + setup + "\" --uninstall");
                    info.SetValue("NoModify", 1);
                    info.SetValue("NoRepair", 1);
                }
            }
            catch
            {
                if (added) UserPath.Remove(environment, bin);
                if (!repair) account.DeleteSubKey(Entry, false);
                throw;
            }
        }
    }

    public void Install(Action<string> progress) { Change(false, progress); }
    public void Remove(Action<string> progress) { Change(true, progress); }

    void Change(bool remove, Action<string> progress)
    {
        string parent = Directory.CreateDirectory(Path.GetDirectoryName(root)).FullName;
        bool repair = Installed;
        if (!repair && (remove || (Directory.Exists(root) && Directory.GetFileSystemEntries(root).Length > 0)))
            throw new IOException("This is not a managed RYPE installation. Setup left the folder untouched.\n" + root);
        string stage = Directory.CreateDirectory(Path.Combine(parent, ".rype-" + Guid.NewGuid().ToString("N"))).FullName;
        string backup = Path.Combine(stage, "backup");
        var moved = new List<string>();
        var written = new List<string>();
        bool keepBackup = false;
        try
        {
            Report(progress, remove ? "Checking installed files" : "Unpacking the compiler and input modules");
            var files = Payload(stage, remove);
            if (!remove)
            {
                Report(progress, "Locating Visual Studio C++ and the Windows SDK");
                Toolchain.Configure(stage);
                Report(progress, "Compiling and running a gamepad test");
                Verify(stage);
            }
            Report(progress, remove ? "Removing RYPE and updating PATH" : "Installing files and updating your PATH");
            // Move only package files. Keep user projects and other files in
            // the folder intact, including across repairs and uninstall.
            try
            {
                foreach (string name in files)
                {
                    string path = Destination(root, name);
                    if (File.Exists(path))
                    {
                        string saved = Destination(backup, name);
                        Directory.CreateDirectory(Path.GetDirectoryName(saved));
                        File.Move(path, saved);
                        moved.Add(name);
                    }
                    if (!remove)
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(path));
                        File.Move(Destination(stage, name), path);
                        written.Add(name);
                    }
                }
                Register(remove, repair);
            }
            catch
            {
                try
                {
                    foreach (string name in written) File.Delete(Destination(root, name));
                    foreach (string name in moved) File.Move(Destination(backup, name), Destination(root, name));
                    if (!repair) foreach (string name in written) RemoveEmptyParents(Destination(root, name), root);
                }
                catch (Exception e)
                {
                    keepBackup = true;
                    throw new IOException("Recovery files are in " + backup, e);
                }
                throw;
            }
            if (remove) foreach (string name in files) RemoveEmptyParents(Destination(root, name), root);
            if (broadcast) UserPath.Broadcast();
        }
        finally
        {
            if (!keepBackup && Path.GetDirectoryName(stage) == parent &&
                Path.GetFileName(stage).StartsWith(".rype-", StringComparison.Ordinal))
            {
                try { Directory.Delete(stage, true); }
                catch (IOException) { } catch (UnauthorizedAccessException) { }
            }
        }
    }
}
