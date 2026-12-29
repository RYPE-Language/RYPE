#nullable enable
using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Rype;

public enum RypeResult { Void }

/// <summary>Owns a native RYPE library. Dispose it when the last call is done.</summary>
public sealed class RypeLibrary : IDisposable
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int CallFunction(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string name, int count,
        [In] nint[] args, out nint output);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void FreeResult(nint output);

    private static readonly UTF8Encoding Utf8 = new(false, true);
    private readonly object gate = new();
    private readonly CallFunction call;
    private readonly FreeResult free;
    private nint handle;

    public RypeLibrary(string path)
    {
        handle = NativeLibrary.Load(Path.GetFullPath(path));
        try
        {
            call = Marshal.GetDelegateForFunctionPointer<CallFunction>(NativeLibrary.GetExport(handle, "rype_call"));
            free = Marshal.GetDelegateForFunctionPointer<FreeResult>(NativeLibrary.GetExport(handle, "rype_free"));
        }
        catch
        {
            NativeLibrary.Free(handle);
            throw;
        }
    }

    private static string Validate(string text)
    {
        if (text.Contains('\0')) throw new ArgumentException("Embedded NUL in RYPE input");
        Utf8.GetByteCount(text); // reject unpaired UTF-16 surrogates before marshalling
        return text;
    }

    private static nint Encode(object? value) => Marshal.StringToCoTaskMemUTF8(value switch
    {
        null => null,
        string text => Validate(text),
        sbyte or short or int or long => Convert.ToString(value, CultureInfo.InvariantCulture),
        _ => throw new ArgumentException("Expected a string, signed integer or null")
    });

    /// <summary>Returns long, string, null for NILE, or RypeResult.Void.</summary>
    public object? Call(string name, params object?[] arguments)
    {
        ArgumentNullException.ThrowIfNull(name);
        ArgumentNullException.ThrowIfNull(arguments);
        lock (gate)
        {
            ObjectDisposedException.ThrowIf(handle == 0, this);
            // The CLR does not marshal string arrays as UTF-8. Encode each element.
            var args = new nint[arguments.Length];
            nint output = 0;
            try
            {
                for (int i = 0; i < args.Length; i++) args[i] = Encode(arguments[i]);
                int status = call(Validate(name), args.Length, args, out output);
                string? text = Marshal.PtrToStringUTF8(output);
                return status switch
                {
                    0 => null,
                    1 => long.Parse(text!, CultureInfo.InvariantCulture),
                    2 => text ?? throw new InvalidOperationException("Missing RYPE string"),
                    3 => RypeResult.Void,
                    _ => throw new InvalidOperationException($"RYPE {status} in {name}: {text}")
                };
            }
            finally
            {
                foreach (nint arg in args) Marshal.FreeCoTaskMem(arg);
                if (output != 0) free(output);
            }
        }
    }

    public void Dispose()
    {
        lock (gate)
        {
            if (handle == 0) return;
            NativeLibrary.Free(handle);
            handle = 0;
        }
    }
}
