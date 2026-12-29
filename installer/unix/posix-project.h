// Filesystem and project discovery for the Linux/macOS command-line host.
// The RYPE parser, type checker and C generator are shared with Windows.
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static _Noreturn void error_at(const char *path, int line, const char *why) {
    fprintf(stderr, "%s:%d:1: error: %s\n", path, line, why);
    exit(1);
}
static _Noreturn void fail(const char *path, const char *why) { error_at(path, 1, why); }
static char *join(const char *left, const char *right) {
    size_t a = strlen(left), b = strlen(right);
    int slash = a && left[a - 1] != '/';
    char *s = r_alloc(a + slash + b + 1);
    memcpy(s, left, a);
    if (slash) s[a++] = '/';
    memcpy(s + a, right, b + 1);
    return s;
}
static char *parent(const char *path) {
    const char *end = strrchr(path, '/');
    return end && end != path ? strndup(path, (size_t)(end - path)) : "/";
}
static char *canonical(const char *path) {
    char *p = realpath(path, NULL);
    if (!p) fail(path, strerror(errno));
    return p;
}
static int regular(const char *path) {
    struct stat st;
    return !lstat(path, &st) && S_ISREG(st.st_mode);
}

static const char *toolchain(void) {
    char path[PATH_MAX];
#ifdef __APPLE__
    uint32_t length = sizeof path;
    if (_NSGetExecutablePath(path, &length)) fail("rype", "compiler path too long");
#else
    ssize_t n = readlink("/proc/self/exe", path, sizeof path);
    if (n <= 0 || (size_t)n >= sizeof path) fail("rype", "cannot locate compiler");
    path[n] = 0;
#endif
    const char *home = parent(canonical(path));
    while (strcmp(home, "/")) {
        if (regular(join(home, "bootstrap/BootStrap.c"))) return home;
        home = parent(home);
    }
    fail("rype", "cannot find bootstrap/BootStrap.c above compiler");
}
static const char *project_dir(const char *arg) {
    const char *dir = canonical(arg ? arg : ".");
    while (!regular(join(dir, "RYPE.toml"))) {
        if (arg || !strcmp(dir, "/")) fail(dir, "missing RYPE.toml");
        dir = parent(dir);
    }
    return dir;
}

typedef struct Buffer {
    char *path, *text;
    struct Buffer *next;
} Buffer;
static Buffer *edits;

static char *read_text(FILE *f, const char *path, size_t n) {
    if (n >= INT_MAX) fail(path, "source too large");
    char *s = r_alloc(n + 1);
    if (fread(s, 1, n, f) != n) fail(path, "incomplete source");
    s[n] = 0;
    if (memchr(s, 0, n)) fail(path, "unexpected NUL byte");
    if (n >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) s += 3;
    return s;
}
static void read_edits(void) {
    // Both supported architectures are little-endian. Lengths count UTF-8 bytes.
    for (;;) {
        uint32_t size[2];
        size_t n = fread(size, 1, sizeof size, stdin);
        if (!n && feof(stdin)) return;
        if (n != sizeof size || !size[0] || size[0] >= PATH_MAX)
            fail("<stdin>", "invalid editor buffer header");
        char *raw = read_text(stdin, "<stdin>", size[0]);
        if (raw[0] != '/') fail(raw, "editor buffer needs an absolute path");
        Buffer *b = r_alloc(sizeof *b);
        *b = (Buffer){canonical(raw), read_text(stdin, raw, size[1]), edits};
        edits = b;
    }
}
static char *read_file(const char *path) {
    for (Buffer *b = edits; b; b = b->next)
        if (!strcmp(b->path, path)) return b->text;
    FILE *f = fopen(path, "rb");
    if (!f) fail(path, strerror(errno));
    struct stat st;
    if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode)) fail(path, "expected regular file");
    char *s = read_text(f, path, (size_t)st.st_size);
    fclose(f);
    return s;
}

typedef struct Dependency {
    const char *key, *dir, *package_root;
    struct Dependency *next;
} Dependency;
typedef struct {
    const char *name, *space, *exclude;
    int library;
    Dependency *deps;
} Project;
enum { GAMEPAD = 1, VR = 2 };
static unsigned packages;
static const char *package_tool; // NULL for offline checks, including editor diagnostics.
static int run_tool(const char *const *args);
static int run_packages(const char *command, const char *dir, const char *source) {
    if (!regular(package_tool)) fail(package_tool, "missing RYPE package tool, reinstall RYPE");
    const char *args[] = {package_tool, command, dir, source, NULL};
    return run_tool(args);
}
static const char *cached_package(const char *root, const char *key, const char *spec) {
    if (!regular(join(root, "RYPE.lock"))) return NULL;
    const char *target = join(root, "target");
    const char *cache = join(target, "packages");
    const char *dir = join(cache, key);
    const char *marker = join(dir, ".rype-source");
    struct stat st;
    if (lstat(target, &st) || !S_ISDIR(st.st_mode) || lstat(cache, &st) || !S_ISDIR(st.st_mode) ||
        lstat(dir, &st) || !S_ISDIR(st.st_mode) || !regular(marker)) return NULL;
    FILE *file = fopen(marker, "rb");
    if (!file) return NULL;
    const unsigned char *p = (const unsigned char *)spec;
    while (*p && fgetc(file) == *p) ++p;
    int matches = !*p && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    return matches ? dir : NULL;
}
static const char valid_chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
static int valid_name(const char *name) {
    size_t n = strlen(name);
    return n && !strchr(" .-", name[0]) && !strchr(" .", name[n - 1]) &&
           strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.- ") == n;
}
static char *trim(char *s) {
    s += strspn(s, " \t\r");
    size_t n = strlen(s);
    while (n && strchr(" \t\r", s[n - 1])) s[--n] = 0;
    return s;
}
static Project manifest(const char *dir, const char *package_root) {
    Project config = {0};
    const char *path = join(dir, "RYPE.toml");
    if (!regular(path)) fail(path, "missing RYPE.toml");
    int section = 0, metadata = 0, deps = 0, version = 0, restored = 0;
    char *next, *line = read_file(path);
    for (int n = 1; line; line = next, ++n) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        char quote = 0;
        for (char *p = line; *p; ++p) {
            if (quote == '"' && *p == '\\' && p[1]) ++p;
            else if (quote && *p == quote) quote = 0;
            else if (!quote && (*p == '"' || *p == '\'')) quote = *p;
            else if (!quote && *p == '#') { *p = 0; break; }
        }
        char *key = trim(line);
        if (!*key) continue;
        if (*key == '[') {
            size_t len = strlen(key);
            if (key[len - 1] != ']') error_at(path, n, "unterminated table");
            key[len - 1] = 0;
            key = trim(key + 1);
            section = !strcmp(key, "RYPE") ? 1 : !strcasecmp(key, "dependencies") ? 2 : 0;
            if ((section == 1 && metadata++) || (section == 2 && deps++))
                error_at(path, n, "duplicate table");
            continue;
        }
        if (!section) continue;
        char *value = strchr(key, '=');
        if (!value) error_at(path, n, "expected key = value");
        *value++ = 0;
        key = trim(key);
        if (section == 1 && strcmp(key, "Project") && strcmp(key, "Version") &&
            strcmp(key, "Namespace") && strcmp(key, "Exclude") && strcmp(key, "Kind")) continue;
        value = trim(value);
        size_t len = strlen(value);
        if (len < 3 || !strchr("\"'", value[0]) || value[0] != value[len-1] ||
            memchr(value+1, value[0], len-2)) error_at(path, n, "expected a nonempty quoted string");
        value[len-1] = 0;
        ++value;
        len -= 2;
        if (section == 2) {
            if (!*key || strspn(key, valid_chars) != strlen(key)) error_at(path, n, "bad dependency key");
            for (Dependency *d = config.deps; d; d = d->next)
                if (!strcmp(key, d->key)) error_at(path, n, "duplicate dependency key");
            Dependency *d = r_alloc(sizeof *d);
            *d = (Dependency){key, NULL, NULL, config.deps};
            config.deps = d;
            if (!strcmp(value, "rype:gamepad")) packages |= GAMEPAD;
            else if (!strcmp(value, "rype:vr")) packages |= VR;
            else if (!strncmp(value, "rype:", 5)) error_at(path, n, "unknown bundled RYPE module");
            else if (!strncmp(value, "ghcr:", 5) ||
                     (!package_root && len >= 5 && !strcasecmp(value + len - 5, ".rypp"))) {
                if (!valid_name(key)) error_at(path, n, "invalid package key");
                // A single restore resolves the whole package graph beneath its local owner.
                if (!package_root && package_tool && !restored) {
                    int status = run_packages("restore", dir, NULL);
                    if (status) exit(status);
                    restored = 1;
                }
                d->package_root = package_root ? package_root : dir;
                d->dir = cached_package(d->package_root, key, value);
                if (!d->dir) error_at(path, n, "package missing or version changed. Run rype use with the quoted dependency value or rype fetch for all");
            } else {
                if (package_root) error_at(path, n, "packaged dependencies must use rype: or ghcr:");
                if (*value == '/' || strpbrk(value, ":\\*?\"<>|")) error_at(path, n, "expected a relative dependency directory");
                d->dir = canonical(join(dir, value));
            }
        } else if (!strcmp(key, "Project")) {
            if (config.name || !valid_name(value)) error_at(path, n, "invalid or repeated Project");
            config.name = value;
        } else if (!strcmp(key, "Namespace")) {
            if (config.space || isdigit((unsigned char)*value) || strchr(value, '-') ||
                strspn(value, valid_chars) != strlen(value)) error_at(path, n, "invalid or repeated Namespace");
            config.space = value;
        } else if (!strcmp(key, "Kind")) {
            if (config.library || strcmp(value, "library")) error_at(path, n, "expected a single Kind = \"library\"");
            config.library = 1;
        } else if (!strcmp(key, "Exclude")) {
            if (config.exclude || !valid_name(value)) error_at(path, n, "expected one direct src folder");
            config.exclude = value;
        } else if (version++) error_at(path, n, "duplicate Version");
    }
    if (!config.name || !version) fail(path, "expected [RYPE] with Project and Version");
    if (!config.space) {
        char *space = r_alloc(strlen(config.name) + 2), *p = space;
        for (const char *s = config.name; *s; ++s) {
            if (strchr(" .-", *s)) continue;
            if (p == space && isdigit((unsigned char)*s)) *p++ = '_';
            *p++ = *s;
        }
        *p = 0;
        config.space = space;
    }
    return config;
}

typedef struct Seen {
    const char *dir;
    int done;
    struct Seen *next;
} Seen;
static Seen *seen;
static size_t capacity;
static void source(const char *path) {
    if (r_filecount == capacity) {
        capacity = capacity ? 2 * capacity : 16;
        r_paths = realloc(r_paths, capacity * sizeof *r_paths);
        r_modules = realloc(r_modules, capacity * sizeof *r_modules);
        if (!r_paths || !r_modules) fail(path, "out of memory");
    }
    r_paths[r_filecount++] = path;
}
static int order_paths(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void scan(const char *dir, const Project *project, unsigned depth, int inside) {
    if (depth > 128) fail(dir, "source nesting is too deep");
    if (depth && regular(join(dir, "RYPE.toml"))) return;
    DIR *stream = opendir(dir);
    if (!stream) fail(dir, strerror(errno));
    struct dirent *entry;
    while ((entry = readdir(stream))) {
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..") || !strcmp(name, ".git") ||
            (!inside && !strcmp(name, "target"))) continue;
        const char *path = join(dir, name);
        struct stat st;
        if (lstat(path, &st)) fail(path, strerror(errno));
        int src = !depth && !strcmp(name, "src");
        if (S_ISLNK(st.st_mode) && (src || inside)) fail(path, "links inside src are unsupported");
        if (S_ISDIR(st.st_mode)) {
            if (depth == 1 && inside && ((project->exclude && !strcmp(name, project->exclude)) ||
                (!strcmp(project->name, "RYPE") && (!strcmp(name, "gamepad") || !strcmp(name, "vr"))))) continue;
            scan(path, project, depth + 1, src || inside);
        } else if (strrchr(name, '.') && !strcasecmp(strrchr(name, '.'), ".ryp")) {
            if (!inside || !S_ISREG(st.st_mode)) fail(path, "expected a regular .ryp file under src");
            source(path);
        }
    }
    closedir(stream);
}

static void collect(const char *dir, Project config, unsigned depth) {
    if (depth > 128) fail(dir, "dependency nesting is too deep");
    Seen *node = r_alloc(sizeof *node);
    *node = (Seen){dir, 0, seen};
    seen = node;
    size_t first = r_filecount;
    scan(dir, &config, 0, 0);
    if (first == r_filecount) fail(dir, "expected .ryp files under src");
    if (!depth) r_local_files = r_filecount;
    qsort(r_paths + first, r_filecount - first, sizeof *r_paths, order_paths);
    size_t prefix = strlen(join(dir, "src/"));
    for (size_t i = first; i < r_filecount; ++i) {
        char *module = join(config.space, r_paths[i] + prefix);
        module[strlen(module) - 4] = 0;
        for (char *p = module; *p; ++p) if (*p == '/') *p = '.';
        r_modules[i] = module;
    }
    for (Dependency *d = config.deps; d; d = d->next) {
        if (!d->dir) continue;
        Seen *prior = seen;
        while (prior && strcmp(prior->dir, d->dir)) prior = prior->next;
        if (!prior) collect(d->dir, manifest(d->dir, d->package_root), depth + 1);
        else if (!prior->done) fail(d->dir, "circular project dependency");
    }
    node->done = 1;
}

static void load_project(const char *home, const char *dir, Project config) {
    collect(dir, config, 0);
    if (packages & GAMEPAD) {
        source(join(home, "src/gamepad/controller.ryp"));
        r_modules[r_filecount - 1] = "RYPE.gamepad.controller";
    }
    if (packages & VR) {
        source(join(home, "src/vr/openxr.ryp"));
        r_modules[r_filecount - 1] = "RYPE.vr.openxr";
    }
    r_sources = r_alloc(r_filecount * sizeof *r_sources);
    for (size_t i = 0; i < r_filecount; ++i) r_sources[i] = read_file(r_paths[i]);
}
