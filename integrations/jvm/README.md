# Calling RYPE from Java and Kotlin

Copy [rype/Rype.java](rype/Rype.java) into your Java source tree under `rype/`. The same class works in a mixed Kotlin/JVM project. It uses the standard Foreign Function and Memory API on Windows x64 with JDK 22 or later. Load only a trusted DLL.

## Java

```java
import java.nio.file.Path;
import rype.Rype;

// Inside your method
try (var library = new Rype(Path.of("Example.dll"))) {
    long answer = (long) library.call("Add", 20, 22);
    System.out.println(answer); // 42
}
```

## Kotlin

```kotlin
import java.nio.file.Path
import rype.Rype

fun main() {
    Rype(Path.of("Example.dll")).use { library ->
        val text = library.call("Greeting", "RYPE") as String
        println(text) // Hello, RYPE!
    }
}
```

Pass strings, signed integers or `null`. For a single Java null argument use `library.call("Name", (Object) null)` to distinguish it from a null varargs array. Results are `Long`, `String`, `null` for `NILE`, or `Rype.Result.VOID` for an empty return. A native error raises `IllegalStateException`. Embedded NUL and invalid text raise `IllegalArgumentException`. The binding releases native results, including diagnostics.

## Run the example checks

From the repository root after building RYPE, compile the example DLL and the shared wrapper. Use `--enable-native-access=ALL-UNNAMED` for these classpath examples. For named modules, grant access to the module containing `rype.Rype`.

```powershell
.\target\release\rype.exe compile integrations\example --name Example
Set-Location integrations\jvm
$dll = '..\example\target\release\Example.dll'
javac --release 22 -encoding UTF-8 -d target rype\Rype.java JavaExample.java
java --enable-native-access=ALL-UNNAMED -cp target JavaExample $dll
```

To run [KotlinExample.kt](KotlinExample.kt) as well, use a Kotlin compiler with JVM target 22 support in the same shell.

```powershell
kotlinc -cp target -jvm-target 22 -include-runtime -d target\example.jar KotlinExample.kt
java --enable-native-access=ALL-UNNAMED -cp 'target;target\example.jar' KotlinExampleKt $dll
```

The examples check arithmetic, UTF-8 strings, `NILE`, invalid arguments and successful calls after an error. They exit with a failure if a check fails.
