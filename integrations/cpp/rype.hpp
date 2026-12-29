#pragma once

#ifndef RYPE_DYNAMIC
#define RYPE_DYNAMIC
#endif
#include "rype.h"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace rype {

struct Void {};
using Arg = std::variant<std::nullptr_t, std::int64_t, std::string>;
using Value = std::variant<std::nullptr_t, std::int64_t, std::string, Void>;

class Error : public std::runtime_error {
public:
    const std::int32_t status;
    Error(std::int32_t code, const char *message)
        : std::runtime_error(message ? message : "RYPE call failed"), status(code) {}
};

class Library {
    rype_library lib_{};

    static const char *checked(const std::string &s) {
        if (s.find('\0') != std::string::npos)
            throw std::invalid_argument("Embedded NUL in RYPE input");
        return s.c_str();
    }

public:
    explicit Library(const wchar_t *path) {
        if (!rype_open(&lib_, path)) throw std::runtime_error("Cannot load RYPE DLL");
    }

    Library(const Library &) = delete;
    Library &operator=(const Library &) = delete;
    ~Library() { rype_close(&lib_); }

    std::string exports() const { return lib_.exports(); }

    Value call(const std::string &name, std::vector<Arg> args = {}) const {
        if (args.size() > INT32_MAX) throw std::length_error("Too many RYPE arguments");
        std::vector<const char *> argv;
        argv.reserve(args.size());
        for (auto &arg : args) {
            if (auto n = std::get_if<std::int64_t>(&arg)) arg = std::to_string(*n);
            const auto *text = std::get_if<std::string>(&arg);
            argv.push_back(text ? checked(*text) : nullptr);
        }
        char *out = nullptr;
        auto status = lib_.call(checked(name), static_cast<std::int32_t>(args.size()), argv.data(), &out);
        // Release strings and diagnostics with the exporting DLL, even on throw.
        std::unique_ptr<char, rype_free_fn> result(out, lib_.release);
        switch (status) {
            case RYPE_NIL: return nullptr;
            case RYPE_VOID: return Void{};
            case RYPE_STRING:
                if (out) return std::string(out);
                break;
            case RYPE_INT:
                if (out) {
                    std::int64_t value;
                    const char *end = out + std::strlen(out);
                    auto parsed = std::from_chars(out, end, value);
                    if (parsed.ec == std::errc{} && parsed.ptr == end) return value;
                }
                break;
            default: throw Error(status, out);
        }
        throw std::runtime_error("Invalid RYPE result");
    }
};

} // namespace rype
