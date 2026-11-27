/* Hitman: Blood Money, Windows Steam build 26089.  Build as a 32-bit DLL. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

typedef unsigned char Byte;
#define FIELD(type, obj, offset) (*(type *)((Byte *)(obj) + (offset)))
#define THIS __attribute__((thiscall))
typedef Byte (THIS *FrameFn)(void *, int);
typedef void (THIS *RenderFn)(void *);
typedef void (THIS *ClockFn)(void *);
static const FrameFn gameFrame = (FrameFn)0x4547c0;
static const RenderFn gameRender = (RenderFn)0x47e4b0;
static const ClockFn gameClock = (ClockFn)0x451050;
static const double step = 1.0 / 60.0;
static LARGE_INTEGER frequency;
static int64_t lastFrame, lastReport;
static double credit;
static float fraction;
static int fpsLimit, diagnostic, inTick, captured;
static unsigned ticks, draws, blended, fixedClocks;
static double simulatedSeconds;
static wchar_t ini[MAX_PATH], logPath[MAX_PATH];

static int64_t counter(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static void report(const char *msg) {
    HANDLE h = CreateFileW(logPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(h, msg, (DWORD)strlen(msg), &written, NULL);
        CloseHandle(h);
    }
}

/* The engine's locator pool uses a signed generation for each slot. A negative
   value denotes a free slot. The first 48 bytes store its local basis and position. */
typedef struct { float element[12]; } Pose;
typedef struct {
    Pose current, previous, displayed;
    void *owner, *parent;
    int generation, valid, applied;
} Sample;
typedef struct {
    void *vtable;
    unsigned stride, capacity;
    Byte *entries;
    short *generations;
} LocatorPool;
static Sample *samples;
static unsigned capacity, movingCount;
static unsigned *movingSlots;
static Byte *sampledBase;
static void *sampledRoot;

static LocatorPool *worldPool(void) {
    void *geoms = *(void **)0x8b90c0;
    return geoms ? FIELD(LocatorPool *, geoms, 12) : NULL;
}

static void forgetPoses(void) {
    sampledBase = NULL;
    sampledRoot = NULL;
    movingCount = 0;
}

static int resizeSamples(unsigned n) {
    if (capacity == n) return 1;
    Sample *replacement = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof(*samples));
    unsigned *indices = HeapAlloc(GetProcessHeap(), 0, n * sizeof(*movingSlots));
    if (!replacement || !indices) {
        if (replacement) HeapFree(GetProcessHeap(), 0, replacement);
        if (indices) HeapFree(GetProcessHeap(), 0, indices);
        return 0;
    }
    if (samples) HeapFree(GetProcessHeap(), 0, samples);
    if (movingSlots) HeapFree(GetProcessHeap(), 0, movingSlots);
    samples = replacement;
    movingSlots = indices;
    capacity = n;
    forgetPoses();
    return 1;
}

static int continuous(const Pose *a, const Pose *b) {
    /* Cut instantaneously on large angle changes, teleports and invalid data. */
    float rotation = 0, distance = 0;
    for (int i = 0; i < 12; ++i) {
        float d = b->element[i] - a->element[i];
        if (i < 9) rotation += d*d;
        else distance += d*d;
    }
    return rotation < 0.55f && distance < 2500.0f;
}

static void capture(LocatorPool *p, void *root) {
    movingCount = 0;
    if (!p || p->stride != 112 || !p->entries || !p->generations ||
        !p->capacity || p->capacity > 131072 || !resizeSamples(p->capacity)) {
        forgetPoses();
        return;
    }
    int sameScene = sampledBase == p->entries && sampledRoot == root;
    sampledBase = p->entries;
    sampledRoot = root;
    for (unsigned i = 0; i < capacity; ++i) {
        Sample *s = &samples[i];
        int gen = p->generations[i];
        if (gen < 0) { s->valid = 0; continue; }
        Byte *entry = p->entries + i * p->stride;
        void *owner = FIELD(void *, entry, 0x60);
        void *parent = FIELD(void *, entry, 0x50);
        Pose pose;
        memcpy(&pose, entry, sizeof(pose));
        int match = sameScene && s->valid && gen == s->generation &&
                    owner == s->owner && parent == s->parent;
        if (match && memcmp(&s->current, &pose, sizeof(pose)) &&
            continuous(&s->current, &pose)) {
            s->previous = s->current;
            movingSlots[movingCount++] = i;
        }
        s->current = pose;
        s->owner = owner;
        s->parent = parent;
        s->generation = gen;
        s->valid = 1;
    }
}

static int samePool(LocatorPool *p) {
    return p && p->entries == sampledBase && p->stride == 112 && p->capacity == capacity;
}

static void displayPoses(LocatorPool *p, int restore) {
    if (!samePool(p)) return;
    for (unsigned k = 0; k < movingCount; ++k) {
        unsigned i = movingSlots[k];
        Sample *s = &samples[i];
        Byte *entry = p->entries + i * p->stride;
        if (restore && !s->applied) continue;
        s->applied = 0;
        if (p->generations[i] != s->generation || FIELD(void *, entry, 0x60) != s->owner ||
            FIELD(void *, entry, 0x50) != s->parent) continue;
        if (restore) {
            /* Respect any real transform change made by a rendering callback. */
            if (!memcmp(entry, &s->displayed, sizeof(Pose))) memcpy(entry, &s->current, sizeof(Pose));
        } else if (!memcmp(entry, &s->current, sizeof(Pose))) {
            for (int j = 0; j < 12; ++j) {
                float old = s->previous.element[j];
                s->displayed.element[j] = old + (s->current.element[j] - old) * fraction;
            }
            memcpy(entry, &s->displayed, sizeof(Pose));
            s->applied = 1;
            ++blended;
        }
    }
}

static void THIS draw(void *renderer) {
    void *sys = *(void **)0x81f820;
    void *db = FIELD(void *, sys, 0xb8);
    if (!lastFrame || !db || renderer != FIELD(void *,sys,0x97c)) {
        gameRender(renderer);
        return;
    }
    LocatorPool *pool = worldPool();
    if (inTick && !captured) {
        capture(pool, FIELD(void *, db, 0x90));
        captured = 1;
    }
    displayPoses(pool, 0);
    gameRender(renderer);
    displayPoses(worldPool(), 1);
    ++draws;
}

static void THIS updateClock(void *sys) {
    if (!inTick || FIELD(int64_t,sys,0x11f8) || FIELD(Byte,sys,0xb3b) ||
        !FIELD(Byte,sys,0xde1)) {
        gameClock(sys);
        return;
    }
    /* Use Glacier's own fixed-counter input. Its normal update still handles
       pause, slow motion, save offsets and its 1/1024-second game clock. */
    int64_t interval = (int64_t)(FIELD(float,sys,0x60) * step + 0.5);
    FIELD(int64_t,sys,0x1438) = counter() - interval;
    FIELD(int64_t,sys,0x11f8) = interval;
    FIELD(double,sys,0x1440) = step;
    gameClock(sys);
    FIELD(int64_t,sys,0x11f8) = 0;
    simulatedSeconds += FIELD(float,sys,0x50);
    ++fixedClocks;
}

static int ready(void *sys) {
    void *db = FIELD(void *,sys,0xb8);
    void *renderer = FIELD(void *,sys,0x97c);
    void *data = *(void **)0x81f83c;
    return db && renderer && data && FIELD(void *,data,0xa20) &&
           FIELD(uintptr_t,renderer,0) == 0x7628ec && FIELD(Byte,sys,0xb07) &&
           !FIELD(Byte,sys,0x1662) && !FIELD(Byte,sys,0x6d) &&
           FIELD(int,sys,0x48) >= 0 && FIELD(int,db,0xb8) < 0;
}

static void resetSchedule(void) {
    lastFrame = 0;
    credit = 0;
    forgetPoses();
    ticks = draws = blended = fixedClocks = 0;
    simulatedSeconds = 0;
    lastReport = 0;
}

static int64_t pacedTime(void) {
    int64_t now = counter();
    if (fpsLimit && lastFrame) {
        int64_t target = lastFrame + frequency.QuadPart / fpsLimit;
        while (now < target) {
            if ((target - now) * 1000 > frequency.QuadPart * 2) Sleep(1);
            else SwitchToThread();
            now = counter();
        }
    }
    return now;
}

static Byte THIS frame(void *sys, int render) {
    if (!render || inTick || !ready(sys)) {
        if (!inTick) resetSchedule();
        return gameFrame(sys,render);
    }
    int64_t now = pacedTime();
    double elapsed = lastFrame ? (double)(now-lastFrame)/frequency.QuadPart : step;
    lastFrame = now;
    if (elapsed > 0.20) { credit = 0; elapsed = step; forgetPoses(); }
    credit += elapsed;
    int steps = (int)(credit/step);
    credit -= steps*step;
    fraction = (float)(credit/step);
    if (steps > 6) steps = 6;
    Byte result = 1;
    if (!steps) {
        /* Submit the scene between ticks, with presentation-only transforms. */
        draw(FIELD(void *,sys,0x97c));
    } else {
        inTick = 1;
        for (int i = 0; i < steps; ++i) {
            captured = 0;
            result = gameFrame(sys, i+1 == steps);
            ++ticks;
            if (!result || !ready(sys)) { resetSchedule(); break; }
        }
        inTick = 0;
    }
    if (diagnostic && lastFrame) {
        if (!lastReport) lastReport = now;
        double duration = (double)(now-lastReport)/frequency.QuadPart;
        if (duration >= 3.0) {
            char line[320];
            snprintf(line,sizeof(line),"Mission active. Window %.3f s\r\nGameplay updates/s %.2f\r\nRenderer calls/s %.2f\r\nFixed clock calls %u\r\nGame seconds %.4f\r\nInterpolated pose submissions %u\r\n",
                     duration,ticks/duration,draws/duration,fixedClocks,simulatedSeconds,blended);
            report(line);
            ticks = draws = blended = fixedClocks = 0;
            simulatedSeconds = 0;
            lastReport = now;
        }
    }
    return result;
}

static void start(void) {
    HMODULE exe = GetModuleHandleW(NULL);
    wchar_t path[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL,path,MAX_PATH);
    if (!len || len >= MAX_PATH) return;
    wchar_t *name = wcsrchr(path,L'\\');
    if (!name || _wcsicmp(name+1,L"HitmanBloodMoney.exe")) return;
    name[1] = 0;
    if (wcslen(path)+24 >= MAX_PATH) return;
    swprintf(ini,MAX_PATH,L"%lsBloodMoneyTiming.ini",path);
    swprintf(logPath,MAX_PATH,L"%lsBloodMoneyTiming.log",path);
    IMAGE_DOS_HEADER *dos = (void *)exe;
    IMAGE_NT_HEADERS *nt = (void *)((Byte *)exe+dos->e_lfanew);
    if ((uintptr_t)exe != 0x400000 || nt->FileHeader.TimeDateStamp != 0x447ef98a ||
        nt->OptionalHeader.SizeOfImage != 0x5c8000 ||
        strcmp((const char *)0x7552c0,"blood-build3-20060601-26089") ||
        *(FrameFn *)0x75ee68 != gameFrame || *(ClockFn *)0x75ee70 != gameClock ||
        *(RenderFn *)0x762998 != gameRender) {
        report("Unsupported executable or an existing timing/renderer patch. Mod inactive.\r\n");
        return;
    }
    diagnostic = GetPrivateProfileIntW(L"Timing",L"Diagnostics",1,ini) != 0;
    fpsLimit = (int)GetPrivateProfileIntW(L"Timing",L"RenderLimit",144,ini);
    if (fpsLimit && (fpsLimit < 60 || fpsLimit > 1000)) fpsLimit = 144;
    if (!QueryPerformanceFrequency(&frequency)) return;
    HMODULE pinned;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            (LPCWSTR)(uintptr_t)start,&pinned)) return;
    DWORD sysProtect, renderProtect, ignored;
    if (!VirtualProtect((void *)0x75ee68,12,PAGE_READWRITE,&sysProtect)) return;
    if (!VirtualProtect((void *)0x762998,4,PAGE_READWRITE,&renderProtect)) {
        VirtualProtect((void *)0x75ee68,12,sysProtect,&ignored);
        return;
    }
    *(RenderFn *)0x762998 = draw;
    *(ClockFn *)0x75ee70 = updateClock;
    *(FrameFn *)0x75ee68 = frame;
    VirtualProtect((void *)0x762998,4,renderProtect,&ignored);
    VirtualProtect((void *)0x75ee68,12,sysProtect,&ignored);
    if (diagnostic) report("Loaded build 26089. Waiting for an active mission.\r\n");
}

/* The stock renderer queries the optional local NVCPL module at startup.
   Decline the obsolete multi-GPU probe, as it does when NVCPL is absent. */
__declspec(dllexport) int __cdecl NvCplGetDataInt(unsigned query, unsigned *value) {
    static LONG started;
    (void)query;
    if (!InterlockedExchange(&started,1)) start();
    if (value) *value = 0;
    return 0;
}
