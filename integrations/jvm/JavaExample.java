import java.nio.file.Path;
import java.util.Objects;
import rype.Rype;

public class JavaExample {
    static void check(Object expected, Object actual) {
        if (!Objects.equals(expected, actual))
            throw new AssertionError("Expected " + expected + ", got " + actual);
    }

    public static void main(String[] args) {
        if (args.length != 1) throw new IllegalArgumentException("Pass the path to Example.dll");
        try (var lib = new Rype(Path.of(args[0]))) {
            check(42L, lib.call("Add", 20, 22));
            check("Hello, RYPE!", lib.call("Greeting", "RYPE"));
            check(null, lib.call("Divide", 1, 0));
            check(null, lib.call("Add", null, 2));
            check("Hello, 🍌!", lib.call("Greeting", "🍌"));
            check(Long.MAX_VALUE, lib.call("Add", Long.MAX_VALUE, 0));
            try {
                lib.call("Greeting", "a\0b");
                throw new AssertionError("Embedded NUL accepted");
            } catch (IllegalArgumentException expected) { }
            try {
                lib.call("Missing");
                throw new AssertionError("Unknown function accepted");
            } catch (IllegalStateException expected) {
                if (!expected.getMessage().contains("-1")) throw expected;
            }
            check(-2L, lib.call("Divide", -7, 3));
            System.out.println("Java checks passed");
        }
    }
}
