/*
 * Recoil - static recompilation host.
 *
 * A 32-bit host on pcrecomp's runtime/native32 (the native bridge, callbacks
 * and the machine lock; see its header). The lifted Recoil.exe calls the real
 * MFC42.DLL, DirectDraw, DirectSound and DirectInput through the bridge; what
 * is here is only what is specific to this game: the guest image, its folder,
 * its command line, scripted input, frame grabs and the fault report. It
 * started as a copy of the MechWarrior 3 host (same engine, same compiler).
 *
 * Linked at /BASE:0x60000000 (CMakeLists.txt) so 0x00400000 (Recoil.exe) is
 * free when main() maps the image.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <vfw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <io.h>

#include "native32.h"
#include "recomp_trace.h"
#include "gpu3d/gpu3d.h"
#include "gpu3d/d3d6.h"
#include "present/present.h"

extern const uint32_t recoil_entry_va;      /* recomp_dispatch.c */

#define RECOIL_BASE 0x00400000u

static DWORD g_watchdog_s;
static HANDLE g_wd_err;            /* stderr's handle, for the watchdog */

/* Log lines go straight to the handle, not through the CRT's
 * stderr: the stuck thread may hold its lock. */
static void wd_print(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    DWORD w;
    if (n < 0) n = sizeof buf - 1;
    WriteFile(g_wd_err, buf, (DWORD)n, &w, NULL);
}

static int   g_headless;                    /* the --headless child: on a desktop of its own */
static char  g_game[MAX_PATH];              /* the game folder, with a trailing '\' */
static char  g_guest_exe[MAX_PATH], g_guest_cmdline[MAX_PATH + 3];

#define ARG(n) MEM32(g_esp + 4 + 4 * (n))
#define RET(v, nargs) do { g_eax = (uint32_t)(v); g_esp += 4 + 4 * (nargs); } while (0)

/* ------------------------------------------------------------- the guest */

/* The guest is Recoil.exe in the game folder, not this host: its hInstance
 * (icons, dialogs, strings) is GetModuleHandleA(NULL). The CRT startup passes
 * it on to MFC's AfxWinMain, which takes its resources from there. */
static void shim_GetModuleHandleA(void) {
    uint32_t name = ARG(0);
    RET(name ? (uint32_t)(uintptr_t)GetModuleHandleA((const char*)(uintptr_t)name) : RECOIL_BASE, 1);
}

/* GetModuleFileNameA for the guest's handle (or NULL): Recoil.exe, not this
 * host. -1 if h is some other module. */
static int guest_file_name(uint32_t h, char* out, uint32_t size) {
    if (h != 0 && h != RECOIL_BASE) return -1;
    uint32_t n = (uint32_t)strlen(g_guest_exe);
    if (size) {
        if (n >= size) n = size - 1;
        memcpy(out, g_guest_exe, n);
        out[n] = 0;
    }
    return (int)n;
}

static void shim_GetModuleFileNameA(void) {
    uint32_t h = ARG(0), size = ARG(2);
    char* out = (char*)(uintptr_t)ARG(1);
    int n = guest_file_name(h, out, size);
    RET(n >= 0 ? (uint32_t)n : GetModuleFileNameA((HMODULE)(uintptr_t)h, out, size), 3);
}

/* The same, for native MFC42.DLL: CWinApp::SetCurrentHandles asks for
 * m_hInstance's file name, then writes through strrchr(name, '.'). The real
 * call does not know 0x00400000 (mapped, not loaded), returns "" and MFC
 * writes to NULL (MechWarrior 3 found it). */
static DWORD WINAPI native_GetModuleFileNameA(HMODULE h, LPSTR out, DWORD size) {
    int n = guest_file_name((uint32_t)(uintptr_t)h, out, size);
    return n >= 0 ? (DWORD)n : GetModuleFileNameA(h, out, size);
}

/* Point one import of a natively loaded DLL at fn. 0 if not found. */
static int patch_native_import(const char* module, const char* name, void* fn) {
    uint8_t* b = (uint8_t*)GetModuleHandleA(module);
    if (!b) return 0;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dd.VirtualAddress);
         dd.VirtualAddress && d->Name; d++) {
        uint32_t* names = (uint32_t*)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        uint32_t* iat = (uint32_t*)(b + d->FirstThunk);
        for (int i = 0; names[i]; i++) {
            if (IMAGE_SNAP_BY_ORDINAL32(names[i])) continue;
            if (strcmp(((IMAGE_IMPORT_BY_NAME*)(b + names[i]))->Name, name)) continue;
            DWORD old;
            VirtualProtect(&iat[i], 4, PAGE_READWRITE, &old);
            iat[i] = (uint32_t)(uintptr_t)fn;
            VirtualProtect(&iat[i], 4, old, &old);
            return 1;
        }
    }
    return 0;
}

static void shim_GetCommandLineA(void) { RET((uintptr_t)g_guest_cmdline, 0); }

static void shim_ExitProcess(void) {
    fprintf(stderr, "[exit] ExitProcess(%u)\n", ARG(0));
    fflush(stderr);
    ExitProcess(ARG(0));
}

/* The CD check walks the drive roots for a CD-ROM holding the game's files.
 * The game folder holds the disc's files, so it is the only drive, and it is
 * a CD-ROM (the MechWarrior 3 host's answer; these two imports have no other
 * use in a GameZ title). */
static void shim_GetLogicalDriveStringsA(void) {
    uint32_t size = ARG(0), n = (uint32_t)strlen(g_game);
    char* out = (char*)(uintptr_t)ARG(1);
    if (n + 2 > size) { RET(n + 2, 2); return; }
    memcpy(out, g_game, n + 1);
    out[n + 1] = 0;
    RET(n + 1, 2);
}

static void shim_GetDriveTypeA(void) {
    const char* root = (const char*)(uintptr_t)ARG(0);
    RET(root && !_stricmp(root, g_game) ? DRIVE_CDROM : GetDriveTypeA(root), 1);
}

/* The engine fetches DirectDrawCreate and DirectInputCreateA with
 * GetProcAddress (sub_0040C220): it gets the shims an importer gets, so its
 * DirectInput is native32's (the synthetic keyboard and mouse) and its
 * DirectDraw goes through d3d6. */
static void shim_GetProcAddress(void) {
    const char* name = (const char*)(uintptr_t)ARG(1);
    uint32_t va = (uintptr_t)name >> 16 ? native32_shim_va(name) : 0;
    RET(va ? va : (uint32_t)(uintptr_t)GetProcAddress((HMODULE)(uintptr_t)ARG(0), name), 2);
}

/* Failed opens, logged: missing game data shows up as a null deref much
 * later otherwise. */
static void shim_CreateFileA(void) {
    const char* n = (const char*)(uintptr_t)ARG(0);
    HANDLE h = CreateFileA(n, ARG(1), ARG(2), (void*)(uintptr_t)ARG(3), ARG(4), ARG(5), (HANDLE)(uintptr_t)ARG(6));
    if (h == INVALID_HANDLE_VALUE) fprintf(stderr, "[open-miss] CreateFileA %s (%lu)\n", n, GetLastError());
    RET((uintptr_t)h, 7);
}

/* CloseHandle of this process's stdout or stderr is refused and logged:
 * something in the run closed stderr, and the log stopped there. */
static void shim_CloseHandle(void) {
    HANDLE h = (HANDLE)(uintptr_t)ARG(0);
    if (h == GetStdHandle(STD_OUTPUT_HANDLE) || h == GetStdHandle(STD_ERROR_HANDLE) || h == g_wd_err) {
        fprintf(stderr, "[close] CloseHandle(%p) of the host's stdout/stderr refused, from sub_%08X\n",
                (void*)h, g_cur_func);
        RET(TRUE, 1);
        return;
    }
    RET(CloseHandle(h), 1);
}

/* freopen of stdout or stderr: the game's own CRT (MSVCRT.dll) would close
 * the handles this host logs to. The stream is kept as it is instead, so the
 * game's prints land in the host's log. cdecl: the caller pops. */
static void shim_freopen(void) {
    static FILE* (__cdecl * real)(const char*, const char*, FILE*);
    static uint8_t* iob;
    HMODULE crt = GetModuleHandleA("MSVCRT.dll");
    if (!real) real = (FILE*(__cdecl*)(const char*, const char*, FILE*))GetProcAddress(crt, "freopen");
    if (!iob) iob = (uint8_t*)GetProcAddress(crt, "_iob");
    const char* path = (const char*)(uintptr_t)ARG(0);
    uint8_t* stream = (uint8_t*)(uintptr_t)ARG(2);
    if (stream == iob + 0x20 || stream == iob + 0x40) {   /* _iob[1], _iob[2]: 0x20-byte FILEs */
        wd_print("[freopen] %s onto std%s: kept on the host's log\n", path ? path : "(null)",
                 stream == iob + 0x20 ? "out" : "err");
        RET((uintptr_t)stream, 0);
        return;
    }
    RET((uintptr_t)real(path, (const char*)(uintptr_t)ARG(1), (FILE*)stream), 0);
}

/* DirectDrawCreate through native32's own (which fixes up the objects), then
 * pcrecomp's d3d6: the engine's IDirectDraw2 and IDirect3D2 are drawn by
 * gpu3d on Direct3D 11, its 640x480x16 full screen kept in the window. */
static void shim_DirectDrawCreate(void) {
    uint32_t out = ARG(1);
    native32_shim("DirectDrawCreate")();
    if (!g_eax && out && MEM32(out)) d3d6_attach((void*)(uintptr_t)MEM32(out));
}

/* ---- the window: pcrecomp's presenter ------------------------------------
 * d3d6 keeps the game's full screen in its own window (d3d6_window, from its
 * SetCooperativeLevel). At the game's next PeekMessage, on its thread, the
 * window goes to present_attach: resizable, F10's menu, F11 and Alt+Enter,
 * its place and size in recoil.ini. gpu3d draws into it at its size, and
 * ours, under the presenter's procedure, tells d3d6 when the size changed.
 * --classic leaves the window as the game made it (MechWarrior 3's host). */
present_hooks present_title = { .name = "Recoil", .section = "recoil" };
static WNDPROC g_game_proc;
static int g_classic;
static LRESULT CALLBACK host_wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if ((m == WM_SIZE && wp != SIZE_MINIMIZED) ||
        (m == WM_WINDOWPOSCHANGED && !(((WINDOWPOS*)lp)->flags & SWP_NOSIZE) && !IsIconic(h)))
        d3d6_resized();
    if (m == WM_ERASEBKGND) return 1;   /* the swap chain covers it */
    return CallWindowProcA(g_game_proc, h, m, wp, lp);
}
static void attach_window(void) {
    static int done;
    HWND w = (HWND)d3d6_window();
    if (done || !w || g_classic) return;
    done = 1;
    RECT wa, r;   /* the first size: 4:3 at 85% of the work area's height (then the ini's) */
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int ch = (wa.bottom - wa.top) * 85 / 100;
    SetRect(&r, 0, 0, ch * 4 / 3, ch);
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(w, HWND_NOTOPMOST, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE);
    g_game_proc = (WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)host_wndproc);
    present_attach(w);
    g_gpu3d.vsync = g_present.vsync;
    GetClientRect(w, &r);
    fprintf(stderr, "[host] the window: %dx%d (F10 settings, F11 fullscreen)\n", (int)r.right, (int)r.bottom);
}
static void shim_PeekMessageA(void) {
    attach_window();
    RET(PeekMessageA((LPMSG)(uintptr_t)ARG(0), (HWND)(uintptr_t)ARG(1), ARG(2), ARG(3), ARG(4)), 5);
}

void shim_DirectSoundCreate(void);   /* sound.c: --wav */
void sound_tap(const char* path);
void sound_ds(void* ds);

/* The engine makes its DirectSound with CoCreateInstance(CLSID_DirectSound)
 * (the movies use DirectSoundCreate): the --wav tap goes on that one too. */
static void shim_CoCreateInstance(void) {
    static const GUID clsid_ds = { 0x47D4D946, 0x62E8, 0x11CF, { 0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
    const GUID* clsid = (const GUID*)(uintptr_t)ARG(0);
    void** out = (void**)(uintptr_t)ARG(4);
    HRESULT hr = CoCreateInstance(clsid, (LPUNKNOWN)(uintptr_t)ARG(1), ARG(2), (const IID*)(uintptr_t)ARG(3), out);
    if (hr == S_OK && out && clsid && !memcmp(clsid, &clsid_ds, sizeof(GUID))) sound_ds(*out);
    RET(hr, 5);
}

/* The settings are read from HKCU and HKLM\SOFTWARE\Zipper\RECOIL\1.0, and
 * not at all unless both open; the HKLM key is the installer's. There is no
 * installer here (and no admin): HKLM's key is HKCU's. */
#define RECOIL_KEY "SOFTWARE\\Zipper\\RECOIL\\1.0"
static void shim_RegOpenKeyExA(void) {
    HKEY root = (HKEY)(uintptr_t)ARG(0);
    const char* sub = (const char*)(uintptr_t)ARG(1);
    PHKEY out = (PHKEY)(uintptr_t)ARG(4);
    if (root == HKEY_LOCAL_MACHINE && sub && !_stricmp(sub, RECOIL_KEY)) {
        RET(RegCreateKeyExA(HKEY_CURRENT_USER, RECOIL_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, out, NULL), 5);
        return;
    }
    RET(RegOpenKeyExA(root, sub, ARG(2), ARG(3), out), 5);
}

static void shim_RegCreateKeyExA(void) {
    HKEY root = (HKEY)(uintptr_t)ARG(0);
    const char* sub = (const char*)(uintptr_t)ARG(1);
    if (root == HKEY_LOCAL_MACHINE && sub && !_stricmp(sub, RECOIL_KEY)) root = HKEY_CURRENT_USER;
    RET(RegCreateKeyExA(root, sub, ARG(2), (LPSTR)(uintptr_t)ARG(3), ARG(4), ARG(5),
                        (LPSECURITY_ATTRIBUTES)(uintptr_t)ARG(6), (PHKEY)(uintptr_t)ARG(7),
                        (LPDWORD)(uintptr_t)ARG(8)), 9);
}

static native32_shim_t g_shims[] = {
    { "GetProcAddress", shim_GetProcAddress },
    { "PeekMessageA", shim_PeekMessageA },
    { "DSOUND.dll#1", shim_DirectSoundCreate },
    { "CoCreateInstance", shim_CoCreateInstance },
    { "RegOpenKeyExA", shim_RegOpenKeyExA },
    { "RegCreateKeyExA", shim_RegCreateKeyExA },
    { "DirectDrawCreate", shim_DirectDrawCreate },
    { "freopen", shim_freopen },
    { "CloseHandle", shim_CloseHandle },
    { "GetLogicalDriveStringsA", shim_GetLogicalDriveStringsA },
    { "GetDriveTypeA", shim_GetDriveTypeA },
    { "CreateFileA", shim_CreateFileA },
    { "GetModuleHandleA", shim_GetModuleHandleA },
    { "GetModuleFileNameA", shim_GetModuleFileNameA },
    { "GetCommandLineA", shim_GetCommandLineA },
    { "ExitProcess", shim_ExitProcess },
};

/* The movies are Indeo 5 (IV50), as in MechWarrior 3. The game ships the
 * codec, Ir50_32.dll, and its installer registered it; Windows no longer
 * does. Install it for this process only, so ICLocate finds it. */
/* --set NAME=N: one of the game's settings (HKCU\SOFTWARE\Zipper\RECOIL\1.0,
 * which its Options menu writes), as a DWORD, before it starts: FullScreen=0
 * is a window, HWCardFlag=1 the Direct3D card. */
static void set_option(const char* s) {
    char name[64];
    const char* eq = strchr(s, '=');
    HKEY k;
    if (!eq || eq - s >= (int)sizeof name) return;
    memcpy(name, s, eq - s);
    name[eq - s] = 0;
    DWORD v = strtoul(eq + 1, NULL, 0);
    if (RegCreateKeyExA(HKEY_CURRENT_USER, "SOFTWARE\\Zipper\\RECOIL\\1.0", 0, NULL, 0, KEY_SET_VALUE, NULL, &k,
                        NULL) == ERROR_SUCCESS) {
        RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
        RegCloseKey(k);
    }
}

/* A function driver never gets DRV_LOAD/DRV_ENABLE from ICInstall, and
 * Ir50_32 faults in its first query without them: they go to it once, first,
 * with a driver handle it accepts (MechWarrior 3's host, after POD's indeo.c). */
static DRIVERPROC g_ir50;
static LRESULT CALLBACK ir50_proc(DWORD_PTR id, HDRVR drv, UINT msg, LPARAM l1, LPARAM l2) {
    static LONG loaded;
    if (!InterlockedExchange(&loaded, 1)) {
        g_ir50(0, (HDRVR)1, DRV_LOAD, 0, 0);
        g_ir50(0, (HDRVR)1, DRV_ENABLE, 0, 0);
    }
    if (msg == DRV_LOAD || msg == DRV_ENABLE || msg == DRV_DISABLE || msg == DRV_FREE) return 1;
    /* VfW sends a function driver ICM_GETINFO with id 0 and no DRV_OPEN
     * first; the codec reads its instance through that 0 (the read of 0x8
     * in ICLocate). Such a message gets an instance opened once (POD). */
    if (!id && msg >= DRV_USER) {
        static DWORD_PTR shared;
        static ICOPEN open = { sizeof open, ICTYPE_VIDEO, mmioFOURCC('I', 'V', '5', '0'), 0, ICMODE_QUERY };
        if (!shared) shared = (DWORD_PTR)g_ir50(0, (HDRVR)1, DRV_OPEN, 0, (LPARAM)&open);
        id = shared;
    }
    return g_ir50(id, drv ? drv : (HDRVR)1, msg, l1, l2);
}

static void install_indeo(void) {
    HMODULE ir50 = LoadLibraryA("Ir50_32.dll");
    g_ir50 = ir50 ? (DRIVERPROC)GetProcAddress(ir50, "DriverProc") : NULL;
    if (!g_ir50 || !ICInstall(ICTYPE_VIDEO, mmioFOURCC('I', 'V', '5', '0'), (LPARAM)ir50_proc, NULL, ICINSTALL_FUNCTION))
        fprintf(stderr, "  warning: Indeo 5 codec not installed, the movies will not play\n");
}

/* ---- --shot S FILE: the frames the game presents --------------------------
 * Taken from the surface the game flips or blits to the primary
 * (native32_on_present): on the private desktop of --headless a GDI copy of
 * the window is black. The Earth Siege 2 host's grab. */
static DWORD g_shot_s[16];
static char g_shot_file[16][MAX_PATH];
static int g_shots;
static volatile LONG g_shot_due = -1;

static void write_bmp(const char* file, int w, int h, const uint8_t* bgr, DWORD stride) {
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + stride * h, 0, 0, sizeof fh + sizeof bh };
    FILE* f = fopen(file, "wb");
    if (!f) return;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    fwrite(bgr, stride * h, 1, f);
    fclose(f);
    wd_print("[shot] %dx%d -> %s\n", w, h, file);
}

static void on_present(void* surf, int version) {
    static unsigned frames;
    if (++frames == 1 || (frames & 1023) == 0) wd_print("[present] frame %u (v%d)\n", frames, version);
    LONG due = g_shot_due;
    if (due < 0) return;
    typedef HRESULT (WINAPI *lock_t)(void*, RECT*, void*, DWORD, HANDLE);
    typedef HRESULT (WINAPI *unlock_t)(void*, void*);
    void** vt = *(void***)surf;
    uint8_t d[0x7C] = { 0 };                    /* DDSURFACEDESC (0x6C) or DDSURFACEDESC2 (0x7C) */
    *(DWORD*)d = version == 1 ? 0x6C : 0x7C;
    if (((lock_t)vt[25])(surf, NULL, d, 1 /* DDLOCK_WAIT */, NULL)) return;
    int w = *(int*)(d + 0x0C), h = *(int*)(d + 0x08), pitch = *(int*)(d + 0x10);
    int bits = (int)*(uint32_t*)(d + 0x54);
    uint32_t rmask = *(uint32_t*)(d + 0x58);
    const uint8_t* src = *(const uint8_t**)(d + 0x24);
    DWORD stride = (w * 3 + 3) & ~3u;
    uint8_t* out = (uint8_t*)calloc(stride, h);
    for (int y = 0; out && y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* o = out + (h - 1 - y) * stride + x * 3;
            if (bits == 16) {
                uint16_t p = ((const uint16_t*)(src + y * pitch))[x];
                int r5 = rmask == 0x7C00 ? (p >> 10) & 31 : p >> 11;
                int g = rmask == 0x7C00 ? ((p >> 5) & 31) << 3 : ((p >> 5) & 63) << 2;
                o[0] = (uint8_t)((p & 31) << 3); o[1] = (uint8_t)g; o[2] = (uint8_t)(r5 << 3);
            } else if (bits == 32) {
                memcpy(o, src + y * pitch + x * 4, 3);
            }
        }
    ((unlock_t)vt[32])(surf, NULL);
    if (out) write_bmp(g_shot_file[due], w, h, out, stride);
    free(out);
    InterlockedExchange(&g_shot_due, -1);
}

/* No frame presented (a dialog, the GDI front end): the desktop's pixels,
 * which are this process's own under --headless. */
static void gdi_shot(const char* file) {
    /* Never under --headless: on the hidden desktop this reads the physical
     * screen (the user's own windows). */
    if (g_headless) { printf("[shot] no frame presented; GDI shots are off under --headless\n"); return; }
    HDC scr = GetDC(NULL), dc = CreateCompatibleDC(scr);
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    uint8_t* px = NULL;
    HBITMAP bm = CreateDIBSection(scr, (BITMAPINFO*)&bh, DIB_RGB_COLORS, (void**)&px, NULL, 0);
    if (bm && px) {
        HGDIOBJ old = SelectObject(dc, bm);
        BitBlt(dc, 0, 0, w, h, scr, 0, 0, SRCCOPY);
        GdiFlush();
        write_bmp(file, w, h, px, (DWORD)((w * 3 + 3) & ~3));
        SelectObject(dc, old);
    }
    if (bm) DeleteObject(bm);
    DeleteDC(dc);
    ReleaseDC(NULL, scr);
}

static DWORD WINAPI shot_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    wd_print("[shot] thread up, %d due\n", g_shots);
    for (int i = 0; i < g_shots; i++) {
        DWORD at = t0 + g_shot_s[i] * 1000, now = GetTickCount();
        if (at > now) Sleep(at - now);
        if (gpu3d_ready() && d3d6_frames()) {      /* the frame gpu3d drew */
            wd_print("[shot] %s (%ld frames)\n", g_shot_file[i], d3d6_frames());
            gpu3d_shot(g_shot_file[i]);
            continue;
        }
        InterlockedExchange(&g_shot_due, i);
        for (int k = 0; k < 150 && g_shot_due >= 0; k++) Sleep(20);
        if (InterlockedExchange(&g_shot_due, -1) >= 0) {
            wd_print("[shot] no frame presented in 3 s: the screen instead\n");
            gdi_shot(g_shot_file[i]);
        }
    }
    return 0;
}

/* ---- scripted input: --key DIK@S[+MS], --click X,Y@S, --command ID@S ------
 * Keys go to native32's synthetic DirectInput keyboard (the game polls it)
 * and as WM_KEYDOWN/UP to its window; clicks and menu commands (the front
 * end's Game/Options menus: Start is 104) as window messages. Posted, never
 * SendInput: under --headless the window is on a desktop of its own. Times
 * count from entering the game. */
enum { IN_KEY, IN_CLICK, IN_COMMAND, IN_ACTIVATE };
static struct { DWORD at, hold; int kind, dik, x, y; } g_input[64];
static int g_ninput;

static BOOL CALLBACK find_window(HWND w, LPARAM out) {
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(w)) { *(HWND*)out = w; return FALSE; }
    return TRUE;
}

static HWND game_window(void) {
    HWND w = FindWindowA("RecoilClass", NULL);
    if (!w) EnumWindows(find_window, (LPARAM)&w);
    return w;
}

static DWORD WINAPI input_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_ninput; i++) {
        DWORD at = t0 + g_input[i].at, now = GetTickCount();
        if (at > now) Sleep(at - now);
        HWND w = game_window();
        if (g_input[i].kind == IN_KEY) {
            UINT vk = MapVirtualKeyA((UINT)g_input[i].dik, 1 /* MAPVK_VSC_TO_VK */);
            LPARAM lp = 1 | ((LPARAM)g_input[i].dik << 16);
            native32_input_key(g_input[i].dik, 1);
            if (w) PostMessageA(w, WM_KEYDOWN, vk, lp);
            Sleep(g_input[i].hold);
            native32_input_key(g_input[i].dik, 0);
            if (w) PostMessageA(w, WM_KEYUP, vk, lp | 0xC0000000);
            wd_print("[key] DIK 0x%02X held %lu ms at %lu ms\n", g_input[i].dik, g_input[i].hold, GetTickCount() - t0);
        } else if (!w) {
            wd_print("[input] no window at %lu ms\n", GetTickCount() - t0);
        } else if (g_input[i].kind == IN_ACTIVATE) {
            /* The engine runs only while it is the active app, and pauses
             * in WaitMessage otherwise: bring its window back and say so. */
            ShowWindow(w, SW_RESTORE);
            SetForegroundWindow(w);
            PostMessageA(w, WM_ACTIVATEAPP, TRUE, 0);
            PostMessageA(w, WM_ACTIVATE, WA_ACTIVE, 0);
            wd_print("[activate] %p at %lu ms\n", (void*)w, GetTickCount() - t0);
        } else if (g_input[i].kind == IN_COMMAND) {
            PostMessageA(w, WM_COMMAND, MAKEWPARAM(g_input[i].x, 0), 0);
            wd_print("[command] %d to %p at %lu ms\n", g_input[i].x, (void*)w, GetTickCount() - t0);
        } else {
            LPARAM xy = MAKELPARAM(g_input[i].x, g_input[i].y);
            /* The game's cursor is DirectInput's (relative): native32's
             * synthetic mouse goes to the top left corner, then to X,Y. */
            native32_input_mouse(-4000, -4000, 0);
            Sleep(150);
            native32_input_mouse(g_input[i].x, g_input[i].y, 0);
            Sleep(150);
            native32_input_button(0, 1);
            Sleep(150);
            native32_input_button(0, 0);
            PostMessageA(w, WM_MOUSEMOVE, 0, xy);
            Sleep(100);
            PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, xy);
            Sleep(100);
            PostMessageA(w, WM_LBUTTONUP, 0, xy);
            wd_print("[click] %d,%d at %lu ms\n", g_input[i].x, g_input[i].y, GetTickCount() - t0);
        }
    }
    return 0;
}

/* "DIK@S[+MS]", "X,Y@S" or "ID@S": seconds may be fractional. */
static int add_input(const char* s, int kind) {
    if (g_ninput >= 64) return 0;
    double at = 0;
    unsigned hold = 120;
    const char* a = strchr(s, '@');
    if (!a) return 0;
    sscanf(a + 1, "%lf+%u", &at, &hold);
    g_input[g_ninput].at = (DWORD)(at * 1000);
    g_input[g_ninput].hold = hold;
    g_input[g_ninput].kind = kind;
    if (kind == IN_CLICK) { if (sscanf(s, "%d,%d", &g_input[g_ninput].x, &g_input[g_ninput].y) != 2) return 0; }
    else if (kind == IN_COMMAND) g_input[g_ninput].x = (int)strtoul(s, NULL, 0);
    else g_input[g_ninput].dik = (int)strtoul(s, NULL, 0);
    g_ninput++;
    return 1;
}

/* ------------------------------------------------------------ reports */

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

/* Added after native32's own handler, so callbacks are resolved first and
 * only real faults get here. */
static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) {
        fprintf(stderr, "[exception] 0x%08lX at 0x%p, in sub_%08X, last native call %s\n",
                r->ExceptionCode, r->ExceptionAddress, g_cur_func, g_cur_import);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    HMODULE in = NULL;
    char mod[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &in))
        GetModuleFileNameA(in, mod, sizeof mod);
    fprintf(stderr, "\n=== fault 0x%08lX at 0x%p (%s+0x%X) ===\n", r->ExceptionCode, r->ExceptionAddress,
            mod, (unsigned)((uintptr_t)r->ExceptionAddress - (uintptr_t)in));
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        ULONG_PTR op = r->ExceptionInformation[0];
        uint32_t at = (uint32_t)r->ExceptionInformation[1];
        fprintf(stderr, "  %s of 0x%08X%s\n", op == 0 ? "read" : op == 1 ? "write" : "execute", at,
                native32_in_guest(at) ? " (inside the guest image)" : at < 0x10000 ? " (null/low)" : "");
    }
    recomp_trace_flush();
    fprintf(stderr, "  in lifted sub_%08X, last native call %s\n", g_cur_func, g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    recomp_dump_trace("fault");
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static HANDLE g_main_thread;

/* The watchdog's list of this process's top-level windows. */
static BOOL CALLBACK list_window(HWND w, LPARAM unused) {
    (void)unused;
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    char cls[64] = "", title[128] = "";
    RECT r = { 0 };
    GetClassNameA(w, cls, sizeof cls);
    GetWindowTextA(w, title, sizeof title);
    GetWindowRect(w, &r);
    wd_print("[window] %p %s \"%s\" %ldx%ld at %ld,%ld%s%s\n", (void*)w, cls, title, r.right - r.left,
             r.bottom - r.top, r.left, r.top, IsWindowVisible(w) ? " visible" : "",
             GetForegroundWindow() == w ? " foreground" : "");
    return TRUE;
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    Sleep(g_watchdog_s * 1000);
    /* Where the guest's thread is now: a hang inside a native call shows here. */
    CONTEXT c = { 0 };
    c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    SuspendThread(g_main_thread);
    wd_print("\n[watchdog] %lu s: in sub_%08X, last native call %s, %u indirect calls\n",
             g_watchdog_s, g_cur_func, g_cur_import, g_icall_count);
    if (GetThreadContext(g_main_thread, &c)) {
        HMODULE in = NULL;
        char mod[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)(uintptr_t)c.Eip, &in))
            GetModuleFileNameA(in, mod, sizeof mod);
        wd_print("[watchdog] main thread at %08lX (%s+0x%X) esp=%08lX eax=%08lX ecx=%08lX\n", c.Eip, mod,
                 (unsigned)(c.Eip - (uintptr_t)in), c.Esp, c.Eax, c.Ecx);
        for (int i = 0; i < 48; i++) {          /* return-address candidates on its stack */
            uint32_t v = ((uint32_t*)(uintptr_t)c.Esp)[i];
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCSTR)(uintptr_t)v, &in) && GetModuleFileNameA(in, mod, sizeof mod))
                wd_print("    [esp+%02X] %08X %s+0x%X\n", i * 4, v, strrchr(mod, '\\') + 1,
                         (unsigned)(v - (uintptr_t)in));
        }
    } else wd_print("[watchdog] no context (%lu)\n", GetLastError());
    EnumWindows(list_window, 0);
    native32_dump_icalls(8);
    recomp_dump_trace("watchdog");
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

int main(int argc, char** argv) {
    const char* game = "game";
    int run = 0;
    /* Redirected stderr is block-buffered, and the guest can end the process
     * natively (TerminateProcess, MSVCRT's exit): keep every line. */
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    /* --headless: run again on a desktop of its own that is never shown (safe
     * over RDP and on a test VM); this process waits and passes on the code. */
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless") && (rc = native32_headless()) >= 0) return rc;
    }
    g_headless = GetEnvironmentVariableA("NATIVE32_HEADLESS", NULL, 0) != 0;
    /* A console this host was started in stays out of the way: in front, it
     * takes the active app away from the game, which then pauses. */
    if (GetConsoleWindow()) ShowWindow(GetConsoleWindow(), SW_MINIMIZE);
    /* A handle of its own for the log: the run loses stderr's (wd_print). */
    DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_ERROR_HANDLE), GetCurrentProcess(), &g_wd_err, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    present_load_settings();   /* recoil.ini beside the program; the command line wins */
    for (int i = 1; i < argc; i++) {
        int n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless")) ;
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && g_shots < 16) {
            g_shot_s[g_shots] = strtoul(argv[++i], NULL, 0);
            GetFullPathNameA(argv[++i], MAX_PATH, g_shot_file[g_shots++], NULL);
        }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc && add_input(argv[++i], IN_KEY)) ;
        else if (!strcmp(argv[i], "--click") && i + 1 < argc && add_input(argv[++i], IN_CLICK)) ;
        else if (!strcmp(argv[i], "--command") && i + 1 < argc && add_input(argv[++i], IN_COMMAND)) ;
        else if (!strcmp(argv[i], "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(argv[i], "--d3d6-log")) g_d3d6.log = 1;
        else if (!strcmp(argv[i], "--classic")) g_d3d6.gpu = 0, g_classic = 1;   /* Windows' own DirectDraw and Direct3D */
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) sound_tap(argv[++i]);
        else if (present_arg(argc, argv, &i)) continue;   /* --fullscreen, --windowed, --vsync 0|1, --no-pad */
        else if (!strcmp(argv[i], "--set") && i + 1 < argc) set_option(argv[++i]);
        else if (!strcmp(argv[i], "--activate") && i + 1 < argc) {
            char s[32];
            _snprintf(s, sizeof s - 1, "0@%s", argv[++i]);
            s[sizeof s - 1] = 0;
            add_input(s, IN_ACTIVATE);
        }
        else if (!strcmp(argv[i], "--callbacks")) native32_trace_callbacks = 1;
        else {
            printf("usage: recoil [--run] [--headless] [--game DIR] [--watchdog S] [--shot S FILE.bmp]\n"
                   "              [--key DIK@S[+MS]] [--click X,Y@S] [--command ID@S] [--activate S] [--set NAME=N]\n"
                   "              [--d3d6-log] [--wav FILE] [--classic] [--fullscreen] [--native-trace] [--callbacks]\n"
                   "  without --run: map and bind Recoil.exe, then stop (no window)\n");
            recomp_trace_help();
            return argv[i][1] == 'h' || argv[i][2] == 'h' ? 0 : 1;
        }
    }
    GetFullPathNameA(game, MAX_PATH - 1, g_game, NULL);
    if (g_game[strlen(g_game) - 1] != '\\') strcat(g_game, "\\");
    _snprintf(g_guest_exe, sizeof g_guest_exe - 1, "%sRecoil.exe", g_game);
    _snprintf(g_guest_cmdline, sizeof g_guest_cmdline - 1, "\"%s\"", g_guest_exe);

    /* MFC42.DLL and MSVCP50.DLL come from the game folder, as they did from
     * the install folder on Windows 98. */
    SetDllDirectoryA(g_game);
    native32_init();
    if (!g_classic) present_dpi_aware();
    native32_allow_heap_code();       /* Direct3D's software rasteriser builds its spans in the heap */
    native32_on_present(on_present);
    install_indeo();
    AddVectoredExceptionHandler(0, crash);
    printf("Recoil recomp host%s\n  lifted functions in dispatch: %u\n",
           g_headless ? " (headless)" : "", recomp_dispatch_count);
    uint32_t span = native32_map(g_guest_exe, RECOIL_BASE);
    if (!span) { fprintf(stderr, "cannot map %s at 0x%08X\n", g_guest_exe, RECOIL_BASE); return 1; }
    printf("  mapped Recoil.exe: 0x%08X-0x%08X\n", RECOIL_BASE, RECOIL_BASE + span);
    int unresolved = native32_bind(RECOIL_BASE, g_shims, (int)(sizeof g_shims / sizeof g_shims[0]));
    printf("  imports bound, %d unresolved\n", unresolved);
    if (unresolved) return 1;
    if (!patch_native_import("MFC42.DLL", "GetModuleFileNameA", native_GetModuleFileNameA))
        fprintf(stderr, "  warning: MFC42.DLL GetModuleFileNameA not patched\n");
    if (!run) {
        printf("\n(dry run: image mapped and bound; --run enters 0x%08X)\n", recoil_entry_va);
        return 0;
    }
    /* The CRT startup takes WinMain's lpCmdLine from MSVCRT's _acmdln, not
     * from GetCommandLineA: give it the guest's, not this host's flags. */
    char** acmdln = (char**)GetProcAddress(GetModuleHandleA("MSVCRT.dll"), "_acmdln");
    if (acmdln) *acmdln = g_guest_cmdline;
    /* The game opens zbd\, maps\ and video\ relative to its own folder. */
    if (!SetCurrentDirectoryA(g_game)) { fprintf(stderr, "cannot enter %s\n", g_game); return 1; }
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_shots) CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
    if (g_ninput) CloseHandle(CreateThread(NULL, 0, input_thread, NULL, 0, NULL));
    if (g_ninput) native32_input_synthetic(1);   /* the scripted keys and mouse reach DirectInput */
    printf("  entering 0x%08X (%d shots, %d inputs)\n\n", recoil_entry_va, g_shots, g_ninput);
    native32_call_guest(recoil_entry_va, 0, NULL);
    printf("\nentry returned eax=%08X\n", g_eax);
    return (int)g_eax;
}
