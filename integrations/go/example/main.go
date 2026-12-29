package main

import (
	"fmt"
	"os"

	"example.com/rype"
)

func main() {
	if len(os.Args) != 2 {
		panic("Pass the path to Example.dll")
	}
	lib, err := rype.Open(os.Args[1])
	if err != nil {
		panic(err)
	}
	defer lib.Close()
	check := func(expected any, name string, args ...any) {
		actual, err := lib.Call(name, args...)
		if err != nil || actual != expected {
			panic(fmt.Sprintf("%s returned %v, expected %v (error %v)", name, actual, expected, err))
		}
	}
	check(int64(42), "Add", 20, 22)
	check("Hello, RYPE!", "Greeting", "RYPE")
	check(nil, "Divide", 1, 0)
	check(nil, "Add", nil, 2)
	check("Hello, 🍌!", "Greeting", "🍌")
	check(int64(9223372036854775807), "Add", int64(9223372036854775807), 0)
	if _, err := lib.Call("Greeting", "a\x00b"); err == nil {
		panic("embedded NUL accepted")
	}
	if _, err := lib.Call("Missing"); err == nil {
		panic("unknown function accepted")
	}
	check(int64(-2), "Divide", -7, 3)
	fmt.Println("Go checks passed")
}
