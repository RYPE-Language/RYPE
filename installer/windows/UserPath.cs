using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using Microsoft.Win32;

internal static class UserPath
{
    // Only compare expanded strings. Rewriting an expanded PATH would freeze
    // variables and copying the process PATH would duplicate machine entries.
    private static string Comparable(string entry)
    {
        return Environment.ExpandEnvironmentVariables(entry.Trim().Trim('"'))
            .Trim().Trim('"').Replace('/', '\\').TrimEnd('\\');
    }

    private static List<string> Read(RegistryKey environment, out RegistryValueKind kind)
    {
        var entries = new List<string>();
        kind = RegistryValueKind.ExpandString;
        if (!Array.Exists(environment.GetValueNames(),
            name => String.Equals(name, "Path", StringComparison.OrdinalIgnoreCase)))
            return entries;

        kind = environment.GetValueKind("Path");
        string path = environment.GetValue("Path", null,
            RegistryValueOptions.DoNotExpandEnvironmentNames) as string;
        if (path == null || (kind != RegistryValueKind.String && kind != RegistryValueKind.ExpandString))
            throw new InvalidOperationException("The user PATH is not a string. It was left unchanged.");

        // Preserve empty entries and quoted directory names containing ';'.
        bool quoted = false;
        int first = 0;
        for (int i = 0; i < path.Length; ++i)
        {
            if (path[i] == '"') quoted = !quoted;
            if (quoted || path[i] != ';') continue;
            entries.Add(path.Substring(first, i - first));
            first = i + 1;
        }
        if (quoted)
            throw new InvalidOperationException("Fix the unmatched quote in your user PATH and try again.");
        entries.Add(path.Substring(first));
        return entries;
    }

    private static string Entry(string bin)
    {
        if (String.IsNullOrWhiteSpace(bin) || bin.IndexOfAny(new[] { '"', '\0', '\r', '\n' }) >= 0)
            throw new ArgumentException("Invalid RYPE bin directory.", "bin");
        return bin.Contains(";") ? "\"" + bin + "\"" : bin;
    }

    internal static bool Add(RegistryKey environment, string bin)
    {
        RegistryValueKind kind;
        List<string> entries = Read(environment, out kind);
        string entry = Entry(bin);
        string target = Comparable(entry);
        if (entries.Exists(item => String.Equals(Comparable(item), target, StringComparison.OrdinalIgnoreCase)))
            return false;

        entries.Add(entry);
        string updated = String.Join(";", entries);
        if (updated.Length >= 32767 || Environment.ExpandEnvironmentVariables(updated).Length >= 32767)
            throw new InvalidOperationException("Your user PATH is too long to add RYPE. It was left unchanged.");
        environment.SetValue("Path", updated, kind);
        return true;
    }

    // Call only if setup added the entry. Preserve any subsequent user edits.
    internal static bool Remove(RegistryKey environment, string bin)
    {
        RegistryValueKind kind;
        List<string> entries = Read(environment, out kind);
        string entry = Entry(bin);
        int index = entries.IndexOf(entry);
        if (index < 0)
        {
            string target = Comparable(entry);
            index = entries.FindIndex(item => String.Equals(Comparable(item), target, StringComparison.OrdinalIgnoreCase));
        }
        if (index < 0) return false;
        entries.RemoveAt(index);
        if (entries.Count == 0) environment.DeleteValue("Path");
        else environment.SetValue("Path", String.Join(";", entries), kind);
        return true;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr SendMessageTimeout(IntPtr window, uint message, UIntPtr wParam,
        string setting, uint flags, uint timeout, out UIntPtr result);

    internal static void Broadcast()
    {
        const uint WM_SETTINGCHANGE = 0x1a, SMTO_ABORTIFHUNG = 2;
        UIntPtr result;
        SendMessageTimeout(new IntPtr(0xffff), WM_SETTINGCHANGE, UIntPtr.Zero,
            "Environment", SMTO_ABORTIFHUNG, 2000, out result);
    }
}
