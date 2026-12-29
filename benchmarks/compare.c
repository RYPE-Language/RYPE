// Standalone Windows x64 benchmark. Run from the repository root.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { MAX_RUNS = 99 };
typedef struct { double ms, mib; } Sample;
static wchar_t root[MAX_PATH], scratch[MAX_PATH];
static HANDLE capture;
static char output[2048];

static void require(int ok, const char *operation) {
    if (!ok) {
        fprintf(stderr, "Benchmark failed during %s (Windows error %lu)\n", operation, GetLastError());
        exit(1);
    }
}

// Only touch known files in the private directory created by this process.
static void clean_outputs(void) {
    DeleteFileW(L"Bench.exe");
    DeleteFileW(L"Bench.pdb");
    DeleteFileW(L"target\\release\\Bench.exe");
    DeleteFileW(L"target\\release\\Bench.obj");
    DeleteFileW(L"target\\release\\Bench.c");
    DeleteFileW(L"target\\release\\Bench.stamp");
    RemoveDirectoryW(L"target\\release");
    RemoveDirectoryW(L"target");
}

static void cleanup(void) {
    CloseHandle(capture);
    clean_outputs();
    DeleteFileW(L"src\\main.ryp");
    DeleteFileW(L"RYPE.toml");
    DeleteFileW(L"main.rs");
    RemoveDirectoryW(L"src");
    SetCurrentDirectoryW(root);
    if (!RemoveDirectoryW(scratch)) fwprintf(stderr, L"Temporary files remain in %ls\n", scratch);
}

static void prepare(void) {
    wchar_t tmp[MAX_PATH], source[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, root);
    require(n && n < MAX_PATH - 50, "resolving the checkout");
    n = GetTempPathW(MAX_PATH, tmp);
    require(n && n < MAX_PATH - 70, "finding TEMP");
    swprintf_s(scratch, MAX_PATH, L"%lsRYPE bench %lu-%llu", tmp, GetCurrentProcessId(), GetTickCount64());
    require(CreateDirectoryW(scratch, NULL) && SetCurrentDirectoryW(scratch), "creating scratch directory");
    atexit(cleanup);
    require(CreateDirectoryW(L"src", NULL), "creating src");
    const wchar_t *inputs[] = { L"RYPE.toml", L"src\\main.ryp", L"main.rs" };
    for (size_t i = 0; i < _countof(inputs); ++i) {
        swprintf_s(source, MAX_PATH, L"%ls\\benchmarks\\%ls", root, inputs[i]);
        require(CopyFileW(source, inputs[i], TRUE), "copying benchmark inputs");
    }
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    capture = CreateFileW(L"output.log", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, &sa,
                          CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    require(capture != INVALID_HANDLE_VALUE, "creating output capture");
}

static SIZE_T tree_memory(HANDLE job) {
    struct { JOBOBJECT_BASIC_PROCESS_ID_LIST list; ULONG_PTR extra[127]; } ids;
    require(QueryInformationJobObject(job, JobObjectBasicProcessIdList, &ids, sizeof(ids), NULL),
            "listing compiler processes");
    SIZE_T bytes = 0;
    for (DWORD i = 0; i < ids.list.NumberOfProcessIdsInList; ++i) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)ids.list.ProcessIdList[i]);
        if (!p && GetLastError() == ERROR_INVALID_PARAMETER) continue; // already exited
        PROCESS_MEMORY_COUNTERS mem = {0};
        require(p && GetProcessMemoryInfo(p, &mem, sizeof(mem)), "sampling working sets");
        bytes += mem.WorkingSetSize;
        CloseHandle(p);
    }
    return bytes;
}

static Sample invoke(const wchar_t *exe, const wchar_t *args, int sample_tree) {
    wchar_t cmd[512];
    swprintf_s(cmd, _countof(cmd), L"\"%ls\" %ls", exe, args);
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = si.hStdError = capture;
    SetFilePointer(capture, 0, NULL, FILE_BEGIN);
    require(SetEndOfFile(capture), "resetting output capture");
    LARGE_INTEGER start, finish, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    require(CreateProcessW(exe, cmd, NULL, NULL, TRUE, sample_tree ? CREATE_SUSPENDED : 0,
                           NULL, NULL, &si, &pi), "starting process");
    SIZE_T peak = 0;
    if (sample_tree) {
        // Assign before the compiler can launch its backend and linker.
        HANDLE job = CreateJobObjectW(NULL, NULL);
        if (!job || !AssignProcessToJobObject(job, pi.hProcess) || ResumeThread(pi.hThread) == (DWORD)-1) {
            TerminateProcess(pi.hProcess, 1);
            require(0, "starting compiler job");
        }
        ULONGLONG deadline = GetTickCount64() + 120000;
        while (WaitForSingleObject(pi.hProcess, 1) == WAIT_TIMEOUT) {
            SIZE_T bytes = tree_memory(job);
            if (bytes > peak) peak = bytes;
            if (GetTickCount64() >= deadline) { TerminateJobObject(job, 1); break; }
        }
        CloseHandle(job);
    }
    if (WaitForSingleObject(pi.hProcess, 120000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        require(0, "waiting for process");
    }
    QueryPerformanceCounter(&finish);
    PROCESS_MEMORY_COUNTERS mem;
    DWORD status = 0, length;
    require(GetProcessMemoryInfo(pi.hProcess, &mem, sizeof(mem)) &&
            GetExitCodeProcess(pi.hProcess, &status), "reading process counters");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    SetFilePointer(capture, 0, NULL, FILE_BEGIN);
    require(ReadFile(capture, output, sizeof(output)-1, &length, NULL), "reading output");
    while (length && (output[length - 1] == '\r' || output[length - 1] == '\n')) --length;
    output[length] = 0;
    if (status) {
        fprintf(stderr, "%ls %ls failed (%lu)\n%s\n", exe, args, status, output);
        exit(1);
    }
    return (Sample){1000.0 * (finish.QuadPart - start.QuadPart) / frequency.QuadPart,
                    max(peak, mem.PeakWorkingSetSize) / 1048576.0};
}

static int reference(int count) {
    int value = 1;
    while (count > 0) value = (value * 17 + count--) % 1000003;
    return value;
}

static Sample run(const wchar_t *exe, int count, int expected) {
    wchar_t arg[16];
    char answer[16];
    swprintf_s(arg, _countof(arg), L"%d", count);
    sprintf_s(answer, sizeof(answer), "%d", expected);
    Sample sample = invoke(exe, arg, 0);
    if (strcmp(output, answer)) {
        fprintf(stderr, "%ls %d printed '%s', expected %s\n", exe, count, output, answer);
        exit(1);
    }
    return sample;
}

static int compare(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *values, int count) {
    qsort(values, count, sizeof(*values), compare);
    return (values[count/2] + values[(count-1)/2]) / 2;
}

int main(int argc, char **argv) {
    int runs = 5, count = 10000000;
    for (int i = 1; i < argc; i += 2) {
        char *end = NULL;
        long n = i+1 < argc ? strtol(argv[i+1], &end, 10) : 0;
        if (n > 0 && !*end && !strcmp(argv[i], "--runs") && n <= MAX_RUNS) runs = n;
        else if (n > 0 && !*end && !strcmp(argv[i], "--iterations") && n <= 1000000000) count = n;
        else { fputs("Usage: compare [--runs 1..99] [--iterations 1..1000000000]\n", stderr); return 2; }
    }
    wchar_t rust[MAX_PATH], rype[MAX_PATH], rustup[MAX_PATH];
    require(SearchPathW(NULL, L"rustc.exe", NULL, MAX_PATH, rust, NULL) != 0, "finding rustc");
    int proxy = SearchPathW(NULL, L"rustup.exe", NULL, MAX_PATH, rustup, NULL) != 0;
    prepare();
    swprintf_s(rype, MAX_PATH, L"%ls\\target\\release\\rype.exe", root);
    require(GetFileAttributesW(rype) != INVALID_FILE_ATTRIBUTES, "locating target\\release\\rype.exe");
    if (proxy) {
        invoke(rustup, L"which rustc", 0);
        require(MultiByteToWideChar(CP_UTF8, 0, output, -1, rust, MAX_PATH), "resolving rustc");
    }
    invoke(rust, L"-V", 0);
    int answer = reference(count);
    printf("%s\n%d trials, %d iterations, expected output %d\n", output, runs, count, answer);
    const wchar_t *compiler[] = {rype, rust};
    const wchar_t *args[] = {L"compile . --name Bench", L"-O main.rs -o Bench.exe"};
    const wchar_t *exe[] = {L"target\\release\\Bench.exe", L".\\Bench.exe"};
    double build_peak[2], build[2][MAX_RUNS], runtime[2][MAX_RUNS], memory[2][MAX_RUNS];
    for (int i = 0; i < 2; ++i) {
        build_peak[i] = invoke(compiler[i], args[i], 1).mib;
        run(exe[i], 0, 1);
        run(exe[i], 1, 18);
        run(exe[i], 27, reference(27));
        run(exe[i], count, answer);
    }
    for (int trial = 0; trial < runs; ++trial) {
        for (int j = 0; j < 2; ++j) {
            int i = j ^ (trial & 1);
            Sample s = run(exe[i], count, answer);
            runtime[i][trial] = s.ms;
            memory[i][trial] = s.mib;
        }
    }
    for (int trial = 0; trial < runs; ++trial) {
        clean_outputs();
        require(GetFileAttributesW(L"target") == INVALID_FILE_ATTRIBUTES &&
                GetFileAttributesW(exe[1]) == INVALID_FILE_ATTRIBUTES, "cleaning previous outputs");
        for (int j = 0; j < 2; ++j) {
            int i = j ^ (trial & 1);
            build[i][trial] = invoke(compiler[i], args[i], 0).ms;
            require(GetFileAttributesW(exe[i]) != INVALID_FILE_ATTRIBUTES, "checking build output");
        }
    }
    puts("         Build ms   Build MiB*     Run ms     Run MiB");
    for (int i = 0; i < 2; ++i)
        printf("%-7s %9.2f %12.2f %10.2f %11.2f\n", i ? "Rust" : "RYPE", median(build[i], runs),
               build_peak[i], median(runtime[i], runs), median(memory[i], runs));
    puts("* Sampled process-tree peak in a separate build. Other columns are medians.");
    return 0;
}
