// posix.h's calls, on Windows' own. The only unit with the crash report that sees the real windows.h
#include <windows.h>
#include <errno.h>
#include <io.h>
#include <stdint.h>
#include <time.h>

extern "C" {

int gtasa_rename(const char *from, const char *to)
{
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
        return 0;
    errno = GetLastError() == ERROR_FILE_NOT_FOUND ? ENOENT : EACCES;
    return -1;
}

int64_t gtasa_pread(int fd, void *buffer, size_t size, int64_t offset)
{
    OVERLAPPED at = {};
    at.Offset = (DWORD)offset;
    at.OffsetHigh = (DWORD)(offset >> 32);
    DWORD done = 0;
    if (ReadFile((HANDLE)_get_osfhandle(fd), buffer, size > 0x40000000 ? 0x40000000 : (DWORD)size, &done, &at))
        return done;
    if (GetLastError() == ERROR_HANDLE_EOF)
        return 0;
    errno = EIO;
    return -1;
}

int gtasa_fnmatch(const char *pattern, const char *name, int flags)
{
    for (; *pattern; pattern++, name++) {
        if (*pattern == '*') {
            do {
                if (gtasa_fnmatch(pattern + 1, name, flags) == 0)
                    return 0;
            } while (*name++);
            return 1;
        }
        if (!*name || (*pattern != '?' && _strnicmp(pattern, name, 1) != 0))
            return 1;
    }
    return *name ? 1 : 0;
}

struct tm *gtasa_localtime_r(const time_t *time, struct tm *result) { return localtime_s(result, time) == 0 ? result : 0; }

}
