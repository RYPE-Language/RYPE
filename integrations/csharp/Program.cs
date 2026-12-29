using System;
using Rype;

if (args.Length != 1) throw new ArgumentException("Pass the path to Example.dll");
using var library = new RypeLibrary(args[0]);
Check(42L, library.Call("Add", 20, 22));
Check("Hello, RYPE!", library.Call("Greeting", "RYPE"));
Check(null, library.Call("Divide", 1, 0));
Check(null, library.Call("Add", null, 2));
Check("Hello, 🍌!", library.Call("Greeting", "🍌"));
Check(long.MaxValue, library.Call("Add", long.MaxValue, 0));
try
{
    library.Call("Greeting", "a\0b");
    throw new Exception("Embedded NUL accepted");
}
catch (ArgumentException) { }
try
{
    library.Call("Missing");
    throw new Exception("Unknown function accepted");
}
catch (InvalidOperationException e) when (e.Message.Contains("-1")) { }
Check(-2L, library.Call("Divide", -7, 3));
Console.WriteLine("C# checks passed");

static void Check(object? expected, object? actual)
{
    if (!Equals(expected, actual))
        throw new Exception($"Expected {expected}, got {actual}");
}
