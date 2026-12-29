import java.nio.file.Path
import rype.Rype

fun main(args: Array<String>) {
    Rype(Path.of(args.single())).use { lib ->
        check(lib.call("Add", 20, 22) == 42L)
        check(lib.call("Greeting", "RYPE") == "Hello, RYPE!")
        check(lib.call("Divide", 1, 0) == null)
        check(lib.call("Add", null, 2) == null)
        check(lib.call("Greeting", "🍌") == "Hello, 🍌!")
        check(runCatching { lib.call("Bad\u0000Name") }.exceptionOrNull() is IllegalArgumentException)
        check(runCatching { lib.call("Add", 20) }.exceptionOrNull() is IllegalStateException)
        check(lib.call("Add", -3L, 5L) == 2L)
        println("Kotlin checks passed")
    }
}
