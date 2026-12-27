// The crash report on Windows, for crash_report.cpp's and crash_notice.cpp's on Linux: crash-<date>-<time>.txt in the user
// folder and the same text in the log, with the addresses from the program's start on, as in the program with symbols
// that the build leaves (llvm-symbolizer --obj=gta_sa.exe --relative-address).
#include <windows.h>
#include <stdio.h>
#include <string>

const char *PortUserDirectory();
const char *PortDiagnosticsLine();
const char *PortBuildId() { return GTASA_PORT_BUILD_ID; }

static void (*describeGame)(char *text, unsigned size);
static HANDLE report;

static void Say(const char *format, ...)
{
    char text[1024];
    va_list list;
    va_start(list, format);
    int length = vsnprintf(text, sizeof(text), format, list);
    va_end(list);
    if (length <= 0)
        return;
    if (length >= (int)sizeof(text))
        length = sizeof(text) - 1;
    DWORD done;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, length, &done, NULL);
    if (report != INVALID_HANDLE_VALUE)
        WriteFile(report, text, length, &done, NULL);
}

// "gta_sa.exe+1a2b3c"
static void SayAddress(const char *before, void *address)
{
    HMODULE module = NULL;
    char name[MAX_PATH] = "?";
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)address, &module);
    if (module)
        GetModuleFileNameA(module, name, sizeof(name));
    const char *file = strrchr(name, '\\');
    Say("%s%s+%llx\n", before, file ? file + 1 : name, (unsigned long long)((char *)address - (char *)module));
}

static LONG WINAPI Crashed(EXCEPTION_POINTERS *crash)
{
    static LONG once;
    if (InterlockedExchange(&once, 1))
        return EXCEPTION_CONTINUE_SEARCH;
    fflush(stdout);
    SYSTEMTIME now;
    GetLocalTime(&now);
    char path[1200];
    snprintf(path, sizeof(path), "%s/crash-%04d%02d%02d-%02d%02d%02d.txt", PortUserDirectory(), now.wYear, now.wMonth, now.wDay,
             now.wHour, now.wMinute, now.wSecond);
    report = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    const EXCEPTION_RECORD *record = crash->ExceptionRecord;
    Say("\n== gta_sa crashed: %08lx, build %s, Windows x86_64 ==\n%s\n", record->ExceptionCode, PortBuildId(), PortDiagnosticsLine());
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        Say("%s %p\n", record->ExceptionInformation[0] ? "writing at" : "reading at", (void *)record->ExceptionInformation[1]);
    SayAddress("at ", record->ExceptionAddress);
    if (describeGame) {
        char text[512] = "";
        describeGame(text, sizeof(text));
        Say("%s\n", text);
    }
    // the callers, by the unwind tables
    CONTEXT context = *crash->ContextRecord;
    for (int i = 0; i < 48 && context.Rip; i++) {
        SayAddress("  ", (void *)context.Rip);
        DWORD64 base;
        PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, NULL);
        if (function) {
            void *data;
            DWORD64 frame;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &data, &frame, NULL);
        } else { // a leaf, or a call through a null pointer
            SIZE_T got;
            DWORD64 to = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), (void *)context.Rsp, &to, sizeof(to), &got))
                break;
            context.Rip = to;
            context.Rsp += 8;
        }
    }
    Say("Please send this at https://github.com/Polarrrris/reSA/issues/new\n");
    if (report != INVALID_HANDLE_VALUE)
        CloseHandle(report);
    TerminateProcess(GetCurrentProcess(), 3); // no destructors, as on Linux
    return EXCEPTION_EXECUTE_HANDLER;
}

void PortCrashReportInstall(void (*describe)(char *text, unsigned size))
{
    describeGame = describe;
    report = INVALID_HANDLE_VALUE;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(Crashed);
}
bool PortCrashNotice() { return false; }
