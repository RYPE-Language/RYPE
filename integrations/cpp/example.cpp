#include "rype.hpp"
#include <iostream>

static void check(bool ok) {
    if (!ok) throw std::runtime_error("Unexpected RYPE result");
}

int wmain(int argc, wchar_t **argv) {
    try {
        if (argc != 2) throw std::invalid_argument("Pass the path to Example.dll");
        rype::Library library(argv[1]);
        check(library.exports().find("Add/2\n") != std::string::npos);
        check(std::get<std::int64_t>(library.call("Add", {20, 22})) == 42);
        check(std::get<std::string>(library.call("Greeting", {"RYPE"})) == "Hello, RYPE!");
        check(std::holds_alternative<std::nullptr_t>(library.call("Divide", {1, 0})));
        check(std::holds_alternative<std::nullptr_t>(library.call("Add", {nullptr, 2})));
        check(std::get<std::string>(library.call("Greeting", {"🍌"})) == "Hello, 🍌!");
        check(std::get<std::int64_t>(library.call("Add", {INT64_MAX, 0})) == INT64_MAX);
        try {
            library.call("Greeting", {std::string("a\0b", 3)});
            throw std::runtime_error("Embedded NUL accepted");
        } catch (const std::invalid_argument &) {}
        try {
            library.call("Missing");
            throw std::runtime_error("Unknown function accepted");
        } catch (const rype::Error &e) {
            check(e.status == RYPE_NOT_FOUND);
        }
        check(std::get<std::int64_t>(library.call("Divide", {-7, 3})) == -2);
        std::cout << "C++ checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
