#define RYPE_DYNAMIC
#include "../c/rype.h"
#include <lua.h>
#include <lauxlib.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define LIBRARY "RYPE.library"
_Static_assert(sizeof(lua_Integer) >= sizeof(int64_t), "RYPE needs 64-bit Lua integers");

static const char *text(lua_State *L, int index) {
    luaL_checktype(L, index, LUA_TSTRING);
    size_t len;
    const char *s = lua_tolstring(L, index, &len);
    if (memchr(s, 0, len) || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0))
        luaL_argerror(L, index, "expected UTF-8 without embedded NUL");
    return s;
}

static int open_library(lua_State *L) {
    const char *path = text(L, 1);
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide = lua_newuserdatauv(L, n * sizeof *wide, 0);
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, n))
        return luaL_error(L, "Invalid RYPE DLL path");
    rype_library *lib = lua_newuserdatauv(L, sizeof *lib, 0);
    *lib = (rype_library){0};
    luaL_setmetatable(L, LIBRARY);
    if (!rype_open(lib, wide)) return luaL_error(L, "Cannot open RYPE DLL %s", path);
    return 1;
}

static int close_library(lua_State *L) {
    rype_close(luaL_checkudata(L, 1, LIBRARY));
    return 0;
}

static rype_library *active(lua_State *L) {
    rype_library *lib = luaL_checkudata(L, 1, LIBRARY);
    if (!lib->handle) luaL_error(L, "RYPE library is closed");
    return lib;
}

static int list_exports(lua_State *L) {
    const char *p = active(L)->exports();
    lua_newtable(L);
    lua_Integer index = 1;
    while (p && *p) {
        size_t len = strcspn(p, "\r\n");
        if (len) {
            lua_pushlstring(L, p, len);
            lua_seti(L, -2, index++);
        }
        p += len;
        p += strspn(p, "\r\n");
    }
    return 1;
}

// A protected copy lets the DLL release its result even if Lua runs out of memory.
static int copy_result(lua_State *L) {
    lua_pushstring(L, lua_touserdata(L, 1));
    return 1;
}

static int call(lua_State *L) {
    int count = lua_gettop(L) - 2;
    const char *name = text(L, 2);
    const char *local[16];
    const char **args = count <= 16 ? local : lua_newuserdatauv(L, count * sizeof *args, 0);
    for (int i = 0; i < count; ++i) {
        int slot = i + 3;
        if (lua_isnil(L, slot)) args[i] = NULL;
        else if (lua_isinteger(L, slot)) args[i] = lua_tostring(L, slot);
        else args[i] = text(L, slot);
    }
    rype_library *lib = active(L);
    char *out = NULL;
    int32_t kind = lib->call(name, count, args, &out);
    if (out && (kind == RYPE_STRING || kind < 0)) {
        lua_pushcfunction(L, copy_result);
        lua_pushlightuserdata(L, out);
        int status = lua_pcall(L, 1, 1, 0);
        lib->release(out);
        if (status != LUA_OK || kind < 0) return lua_error(L);
        return 1;
    }
    if (out && kind == RYPE_INT) {
        char *end;
        errno = 0;
        int64_t value = strtoll(out, &end, 10);
        int invalid = errno || end == out || *end;
        lib->release(out);
        if (invalid) return luaL_error(L, "Invalid integer from RYPE");
        lua_pushinteger(L, value);
        return 1;
    }
    if (out) lib->release(out);
    if (kind == RYPE_VOID) return 0;
    if (kind != RYPE_NIL) return luaL_error(L, "RYPE call failed (%d)", kind);
    lua_pushnil(L);
    return 1;
}

__declspec(dllexport) int luaopen_rype(lua_State *L) {
    static const luaL_Reg methods[] = {
        {"call", call}, {"exports", list_exports}, {"close", close_library},
        {"__close", close_library}, {"__gc", close_library}, {NULL, NULL}
    };
    static const luaL_Reg module[] = {{"open", open_library}, {NULL, NULL}};
    luaL_newmetatable(L, LIBRARY);
    luaL_setfuncs(L, methods, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    luaL_newlib(L, module);
    return 1;
}
