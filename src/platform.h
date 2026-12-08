#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <gtk/gtk.h>
#include <signal.h>
#endif

struct Sleber;
typedef struct Sleber Sleber;
/* Opaque, per-platform GUI state (defined in platform_linux.c / platform_windows.c). */
typedef struct PlatformGui PlatformGui;

#ifdef _WIN32
typedef LARGE_INTEGER PerfTimerType;
typedef HANDLE ThreadType;
typedef DWORD ThreadReturn;
typedef void* ThreadArg;
//typedef LPTHREAD_START_ROUTINE ThreadFunction;
typedef ThreadReturn(*ThreadFunction)(ThreadArg);
typedef LONG AtomicIntType;
typedef CRITICAL_SECTION MutexType;
typedef CONDITION_VARIABLE ConditionVariable;

typedef struct WindowContext {
    HWND hwnd;
    HDC hdc;
} WindowContext;

typedef struct BitmapType {
    HBITMAP bitmap;
    uint16_t width;
    uint16_t height;
} BitmapType;
#ifdef DEBUG
#define debugstop __debugbreak()
#else
#define debugstop
#endif

#else
typedef struct timespec PerfTimerType;
typedef pthread_t ThreadType;
typedef void* (*ThreadFunction)(void*);
typedef void* ThreadReturn;
typedef void* ThreadArg;
typedef int AtomicIntType;
typedef pthread_mutex_t MutexType;
typedef pthread_cond_t ConditionVariable;

typedef struct BitmapType {
    uint32_t* pPixels;
    uint16_t width;
    uint16_t height;
} BitmapType;

typedef GtkWidget* WindowContext;
#define debugstop raise(SIGTRAP)
#endif

#ifdef DEBUG
#define DEBUG_ASSERT(condition, ...) assert(condition)
#else
#define DEBUG_ASSERT(condition, ...) ((void)0)
#endif

#include <stdint.h>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

static inline int bitcount64(uint64_t x) {
#if defined(__clang__) || defined(__GNUC__)
	// Covers GCC, Linux Clang, Apple Clang (macOS), MinGW, and Clang-cl
	return __builtin_popcountll(x);

#elif defined(_MSC_VER)
	// Covers MSVC on Windows
#if defined(_M_X64) || defined(_M_ARM64)
	return (int)__popcnt64(x);
#else
	// 32-bit Windows (x86 / ARM32) fallback using two 32-bit intrinsics
	return (int)(__popcnt((uint32_t)x) + __popcnt((uint32_t)(x >> 32)));
#endif

#else
	// Portable SWAR (SIMD Within A Register) fallback for unknown compilers
	x = x - ((x >> 1) & 0x5555555555555555ULL);
	x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
	x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
	return (int)((x * 0x0101010101010101ULL) >> 56);
#endif
}


typedef struct { int32_t x, y; } I32Point;
typedef struct { uint16_t x, y; } I16Vec2;
typedef struct { uint16_t x, y, w, h; } Area;
static inline I16Vec2 ToI16Vec2(int x, int y) { return (I16Vec2) { (uint16_t)x, (uint16_t)y }; }
static inline Area ToArea(int x, int y, int w, int h) { return (Area) { x>0 ? (uint16_t)x : 0, y > 0 ? (uint16_t)y : 0, (uint16_t)w, (uint16_t)h }; }

static inline Area MergeArea(const Area a, const Area b) {
    uint16_t x0 = a.x < b.x ? a.x : b.x;
    uint16_t y0 = a.y < b.y ? a.y : b.y;
    uint16_t x1 = (a.x + a.w) > (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    uint16_t y1 = (a.y + a.h) > (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    return (Area) { x0, y0, x1 - x0, y1 - y0 };
}

FILE* OpenFileUTF8(const char* path_utf8, const char* mode);
struct PlatformGui* CreateGuiData(void);
Sleber* AppNew(void);

int StartThread(ThreadType* thread, size_t stack, ThreadFunction func, void* arg, const char* name);
int JoinThread(ThreadType* thread);
void InitMutex(MutexType* m);
void DestroyMutex(MutexType* m);
void LockMutex(MutexType* m);
void UnlockMutex(MutexType* m);
void InitConditionVariable(ConditionVariable* c);
void DestroyConditionVariable(ConditionVariable* c);
void WaitConditionVariable(ConditionVariable* c, MutexType* m);
void AwakeConditionVariable(ConditionVariable* c);
PerfTimerType GetPerfCounter(void);
double PerfCounterToSeconds(PerfTimerType start, PerfTimerType end);

struct Int2 {
	int x;
	int y;
};

void UpdateStatus(Sleber* app, const char* message_utf8);
WindowContext GetWindowContext(Sleber* app);
WindowContext GetPaletteContext(Sleber* app);
WindowContext GetColorPickerContext(Sleber* app);
void ReleaseWindowContext(Sleber* app, WindowContext context);

BitmapType CreateUIBitmap(int width, int height, void **pixels, WindowContext context);

void OpenColorPickerAt(Sleber* app, const I32Point sp);

void InvalidateDraw(Sleber *app, Area area);
void InvalidatePalette(Sleber *app, Area area);
void InvalidateColorPicker(Sleber* app);
void StartRecountCountdown(Sleber* app, int milliseconds);
void StopRecountCountdown(Sleber* app);

#ifdef DEBUG
static inline void DebugLog(const char* format, ...) {
    va_list args;
    va_start(args, format);
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), format, args);
    puts(buffer);
#ifdef _WIN32
    OutputDebugStringA(buffer);
#endif
    va_end(args);
}
#else
#define DebugLog(...)
#endif

#endif


