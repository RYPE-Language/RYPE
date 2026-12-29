package rype;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.lang.invoke.MethodHandle;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.Objects;

import static java.lang.foreign.ValueLayout.ADDRESS;
import static java.lang.foreign.ValueLayout.JAVA_INT;

/** Loads a RYPE DLL using the JDK 22+ Foreign Function and Memory API. */
public final class Rype implements AutoCloseable {
    public enum Result { VOID }

    private final Arena library = Arena.ofShared();
    private final MethodHandle call, free;

    public Rype(Path path) {
        try {
            var linker = Linker.nativeLinker();
            var symbols = SymbolLookup.libraryLookup(path.toAbsolutePath().normalize(), library);
            call = linker.downcallHandle(symbols.find("rype_call").orElseThrow(),
                FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, ADDRESS, ADDRESS));
            free = linker.downcallHandle(symbols.find("rype_free").orElseThrow(),
                FunctionDescriptor.ofVoid(ADDRESS));
        } catch (RuntimeException | Error failure) {
            library.close();
            throw failure;
        }
    }

    private static MemorySegment encode(Arena arena, Object value) {
        if (value == null) return MemorySegment.NULL;
        if (!(value instanceof String || value instanceof Long || value instanceof Integer ||
              value instanceof Short || value instanceof Byte))
            throw new IllegalArgumentException("Expected a string, signed integer or null");
        String text = value.toString();
        if (text.indexOf('\0') >= 0 || !StandardCharsets.UTF_8.newEncoder().canEncode(text))
            throw new IllegalArgumentException("Invalid UTF-8 text or embedded NUL");
        return arena.allocateFrom(text);
    }

    /** Returns Long, String, null for NILE, or Result.VOID. */
    public synchronized Object call(String name, Object... arguments) {
        if (!library.scope().isAlive()) throw new IllegalStateException("Library is closed");
        Objects.requireNonNull(name, "name");
        try (var arena = Arena.ofConfined()) {
            var argv = arguments.length == 0 ? MemorySegment.NULL : arena.allocate(ADDRESS, arguments.length);
            for (int i = 0; i < arguments.length; i++)
                argv.setAtIndex(ADDRESS, i, encode(arena, arguments[i]));
            var out = arena.allocate(ADDRESS);
            int status = (int) call.invokeExact(encode(arena, name), arguments.length, argv, out);
            var ptr = out.get(ADDRESS, 0);
            try {
                String text = ptr.address() == 0 ? null : ptr.reinterpret(Integer.MAX_VALUE).getString(0);
                return switch (status) {
                    case 0 -> null;
                    case 1 -> Long.valueOf(text);
                    case 2 -> Objects.requireNonNull(text, "Missing RYPE string");
                    case 3 -> Result.VOID;
                    default -> throw new IllegalStateException("RYPE " + status + " in " + name + ": " + text);
                };
            } finally {
                if (ptr.address() != 0) free.invokeExact(ptr);
            }
        } catch (RuntimeException | Error failure) {
            throw failure;
        } catch (Throwable failure) {
            throw new IllegalStateException("Native call failed", failure);
        }
    }

    @Override public synchronized void close() {
        if (library.scope().isAlive()) library.close();
    }
}
