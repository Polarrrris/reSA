/* The few POSIX calls the Linux port's layer (port/linux/platform) makes that mingw's C library doesn't have, or has with
   another meaning, for the Windows package (docs/linux-port.md#windows). The layer itself is the Linux one: it is
   compiled as on Linux (PLATFORM_LINUX, its stand-in windows.h) and PLATFORM_MINGW says where it runs.
   Included by gtasa_linux_compat.h, before anything else. Paths have forward slashes and are UTF-8 (app.manifest's
   activeCodePage). */
#ifndef GTASA_MINGW_POSIX_H
#define GTASA_MINGW_POSIX_H

/* The system's headers that say __declspec or test _WIN32 have to come before the compat header's own names */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <io.h>
#include <limits.h>
#include <malloc.h>
#include <math.h>
#include <process.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <pthread.h>
#ifdef __cplusplus
#if __cplusplus >= 201103L
#include <mutex>
#endif
extern "C" {
#endif

int gtasa_rename(const char *from, const char *to);           /* replaces the file that is there */
int64_t gtasa_pread(int fd, void *buffer, size_t size, int64_t offset);
int gtasa_fnmatch(const char *pattern, const char *name, int flags); /* * and ?, without case */
struct tm *gtasa_localtime_r(const time_t *time, struct tm *result);

/* The kernel calls that the stand-in windows.h declares and win32.cpp has: the C library, SDL and the graphics driver's
   loader in the same program need Windows' own, so the layer's get other names */
#define ClientToScreen port_ClientToScreen
#define CloseHandle port_CloseHandle
#define CoInitialize port_CoInitialize
#define CoCreateInstance port_CoCreateInstance
#define GUID_All_Objects port_GUID_All_Objects
#define GUID_DSFX_STANDARD_PARAMEQ port_GUID_DSFX_STANDARD_PARAMEQ
#define GUID_SysMouse port_GUID_SysMouse
#define IID_IDirectInput8A port_IID_IDirectInput8A
#define IID_IDirectSound3DBuffer port_IID_IDirectSound3DBuffer
#define IID_IDirectSound3DListener port_IID_IDirectSound3DListener
#define IID_IDirectSoundFXParamEq port_IID_IDirectSoundFXParamEq
#define IID_IKsPropertySet port_IID_IKsPropertySet
#define CoUninitialize port_CoUninitialize
#define CreateFileA port_CreateFileA
#define CreateSemaphoreA port_CreateSemaphoreA
#define CreateThread port_CreateThread
#define DeleteCriticalSection port_DeleteCriticalSection
#define DeleteFileA port_DeleteFileA
#define EnterCriticalSection port_EnterCriticalSection
#define FindClose port_FindClose
#define FindFirstFileA port_FindFirstFileA
#define FindNextFileA port_FindNextFileA
#define GetClientRect port_GetClientRect
#define GetFileAttributesA port_GetFileAttributesA
#define GetFileSize port_GetFileSize
#define GetLastError port_GetLastError
#define GetLocalTime port_GetLocalTime
#define GetTickCount port_GetTickCount
#define IID_IStream port_IID_IStream
#define IID_IUnknown port_IID_IUnknown
#define InitializeCriticalSection port_InitializeCriticalSection
#define InterlockedDecrement port_InterlockedDecrement
#define InterlockedIncrement port_InterlockedIncrement
#define LeaveCriticalSection port_LeaveCriticalSection
#define MoveFileExA port_MoveFileExA
#define MultiByteToWideChar port_MultiByteToWideChar
#define OutputDebugStringA port_OutputDebugStringA
#define QueryPerformanceCounter port_QueryPerformanceCounter
#define QueryPerformanceFrequency port_QueryPerformanceFrequency
#define ReadFile port_ReadFile
#define ReleaseSemaphore port_ReleaseSemaphore
#define ResumeThread port_ResumeThread
#define SetCursorPos port_SetCursorPos
#define SetFilePointer port_SetFilePointer
#define SetFocus port_SetFocus
#define SetLastError port_SetLastError
#define SetThreadPriority port_SetThreadPriority
#define ShowCursor port_ShowCursor
#define Sleep port_Sleep
#define SuspendThread port_SuspendThread
#define TerminateThread port_TerminateThread
#define UpdateWindow port_UpdateWindow
#define WaitForSingleObject port_WaitForSingleObject
#define WriteFile port_WriteFile
#define lstrcatA port_lstrcatA
#define lstrcpyA port_lstrcpyA
#define lstrlenA port_lstrlenA
#define _strdate port_strdate
#define DirectInput8Create port_DirectInput8Create

#ifdef __cplusplus
}
#endif

#define rename gtasa_rename
#define pread gtasa_pread
#define fnmatch gtasa_fnmatch
#undef localtime_r
#define localtime_r gtasa_localtime_r
#define lstat stat /* no links */
#define fsync _commit
#define FNM_CASEFOLD 0
#undef O_RDONLY /* always binary */
#undef O_WRONLY
#undef O_RDWR
#define O_RDONLY (_O_RDONLY | _O_BINARY)
#define O_WRONLY (_O_WRONLY | _O_BINARY)
#define O_RDWR (_O_RDWR | _O_BINARY)
#define O_CLOEXEC 0 /* the game starts no programs */
#define O_NONBLOCK 0
#undef X_OK
#define X_OK 0 /* _access knows none */

#endif
