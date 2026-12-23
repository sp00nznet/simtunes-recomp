/*
 * SimTunes (Maxis, 1996; Toshio Iwai) - static recompilation host.
 *
 * A 32-bit host on pcrecomp's runtime/native32. The game is one exe,
 * SIMTUNES.EXE (MSVC 4.x, static CRT), lifted whole; Miles (mss32.dll) and
 * Smacker (smackw32.dll), both shipped beside it, are the real ones, loaded
 * natively. DirectDraw is softdd (softdd.c), so the desktop's mode never
 * changes and a shot is the game's own surface. MIDI goes to the PC's MIDI
 * device, or nowhere when it has none (the game refuses to start without).
 *
 * The game's clock is one winmm timer, 31 ms a tick: it moves the Bugz and
 * starts their notes. --notes writes every note with its tick and time, and
 * every run ends with the count and how well the notes kept the tempo.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native32.h"
#include "recomp_trace.h"
#include "softdd.h"
#include "softdd_int.h"
#include "present/present.h"
#include "present/present_int.h"   /* present_fit */

static void set_mute(int on);
present_hooks present_title = { .name = "SimTunes", .section = "display", .scale = PRESENT_SHARP, .mute = set_mute };

/* The controller: SimTunes is played with the mouse, so the pad is one. The
 * keys are the game's own shortcuts. */
static const char k_pad_ini[] =
    "; The controller: a stick is the mouse's pointer, and each input presses a key\n"
    "; or a mouse button. Keys: a letter, a digit, F1-F12, ENTER, SPACE, ESCAPE,\n"
    "; TAB, PGUP, PGDN, UPARROW..., [ ] - =, MOUSE1, MOUSE2, NONE.\n"
    "pointer = left_stick\n"
    "pointer_speed = 1\n"
    "a = MOUSE1\n"
    "b = NONE\n"
    "x = SPACE\n"               /* every Bug: stop, go */
    "y = Z\n"                   /* the magnifier while held */
    "lb = [\n"                  /* the colour before, after */
    "rb = ]\n"
    "dpad_left = LEFTARROW\n"   /* the pointer a pixel at a time */
    "dpad_right = RIGHTARROW\n"
    "dpad_up = UPARROW\n"
    "dpad_down = DOWNARROW\n"
    "start = SPACE\n"
    "back = ESCAPE\n";          /* the question whether to quit */

#define EXE_NAME "SIMTUNES.EXE"
#define EXE_BASE 0x00400000u

/* The game's own data, read for the music log only. */
#define GAME_APP    0x00466620u   /* the application object */
#define APP_BUGZ    0x15D8u       /* its four Bugz */
#define APP_MODE    0x0CECu       /* its screen: 0 the painting, 1 the main menu, 11 the tutorial */
#define BUG_SAMPLE  0x0140u       /* a Bug's Miles sample handle */
#define BUG_SPEED   0x05E8u       /* a Bug's speed, an index into ... */
#define STEP_TABLE  0x004689F0u   /* ... pixels moved in a tick (double); a dot is 8 pixels */

static native32_module_t g_mods[] = { { EXE_NAME, EXE_BASE } };
static char g_game_dir[MAX_PATH], g_ini[MAX_PATH], g_notes_file[MAX_PATH];
static DWORD g_watchdog_s;
static int g_fps, g_nin, g_classic;

/* ---- the log ----------------------------------------------------------------
 * A write to a file can block for seconds on a busy disk, and the game's timer
 * thread, which plays the notes, prints. So a line goes to memory here and a
 * thread of its own writes it out. */
#include <stdarg.h>
static struct { volatile LONG full; char t[400]; } g_log[256];
static volatile LONG g_log_in;
static LONG g_log_out;
static void say(const char* f, ...) {
    LONG k = (InterlockedIncrement(&g_log_in) - 1) & 255;
    va_list v;
    if (g_log[k].full) return;      /* ponytail: 256 lines behind: this one is lost */
    va_start(v, f);
    _vsnprintf(g_log[k].t, sizeof g_log[k].t - 1, f, v);
    va_end(v);
    InterlockedExchange(&g_log[k].full, 1);
}
static void log_flush(void) {
    static volatile LONG busy;
    if (InterlockedExchange(&busy, 1)) return;
    for (; g_log[g_log_out & 255].full; g_log_out++) {
        fputs(g_log[g_log_out & 255].t, stdout);
        InterlockedExchange(&g_log[g_log_out & 255].full, 0);
    }
    InterlockedExchange(&busy, 0);
}
static DWORD WINAPI log_thread(LPVOID unused) { for (;;) { (void)unused; log_flush(); Sleep(20); } }

/* Error boxes: logged, answered OK, never shown under --headless (nobody
 * could close one there). */
static int WINAPI st_MessageBoxA(HWND w, LPCSTR text, LPCSTR title, UINT f) {
    say("[messagebox] %s: %s\n", title ? title : "", text ? text : "");
    return softdd_headless || g_nin ? IDOK : MessageBoxA(w, text, title, f);
}

/* Smacker's GDI blit (SMACKW32 #3) of the intro movie: the window's DC is not
 * the screen here. Offsets of a SmackBuf as the game reads them (0x41E9CC,
 * 0x41EBB9): 0 bottom-up, 0x10 pitch, 0x14 height, 0x3C palette, 0x448 bits. */
static uint32_t WINAPI st_SmackBufferBlit(uint8_t* b, HDC dc, int x, int y, int sx, int sy, int w, int h) {
    int pitch = *(int*)(b + 0x10), bh = *(int*)(b + 0x14);
    const uint8_t* px = *(uint8_t**)(b + 0x448);
    (void)dc;
    if (sx < 0 || sy < 0 || sx + w > pitch || sy + h > bh) return 0;
    if (*(int*)b) px += (ptrdiff_t)(bh - 1) * pitch, pitch = -pitch;
    softdd_movie(px + (ptrdiff_t)sy * pitch + sx, pitch, (const RGBQUAD*)(b + 0x3C), x + sx, y + sy, w, h);
    return 0;
}

/* The game's own error reports ("CreateSurface FAILED! ..."). */
static void WINAPI st_OutputDebugStringA(LPCSTR t) { say("[debug] %s\n", t ? t : ""); }

/* ---- sound level ----------------------------------------------------------
 * Miles plays through DirectSound. From one device and buffer of the host's
 * own, dsound's vtables are patched: secondary buffers play in the background
 * too, and Unlock notes the loudest sample mixed. */
#include <psapi.h>
#include <mmreg.h>
#include <dsound.h>
static volatile LONG g_snd_peak = -1;
typedef HRESULT (WINAPI *ds_create_t)(void*, LPCDSBUFFERDESC, void**, void*);
typedef HRESULT (WINAPI *dsb_unlock_t)(void*, void*, DWORD, void*, DWORD);
static ds_create_t g_ds_create;
static dsb_unlock_t g_dsb_unlock;
/* Each buffer's sample size, for the meter: most of the sim's are 8-bit
 * (unsigned, 128 is silence). ponytail: 64 slots, oldest overwritten. */
static struct { void* b; int bits; } g_dsb[64];
static volatile LONG g_ndsb;
static HRESULT WINAPI ds_create(void* ds, LPCDSBUFFERDESC d, void** out, void* outer) {
    DSBUFFERDESC c;
    if (d && !(d->dwFlags & DSBCAPS_PRIMARYBUFFER)) {
        static int n;
        c = *d;
        c.dwFlags |= DSBCAPS_GLOBALFOCUS;
        if (n++ < 8 && d->lpwfxFormat)
            say("[sound] buffer %lu bytes, %u Hz, %u bits, %u ch\n", d->dwBufferBytes, (unsigned)d->lpwfxFormat->nSamplesPerSec,
                   d->lpwfxFormat->wBitsPerSample, d->lpwfxFormat->nChannels);
        d = &c;
    }
    HRESULT r = g_ds_create(ds, d, out, outer);
    if (r == DS_OK && out && *out && d && d->lpwfxFormat) {
        LONG k = InterlockedIncrement(&g_ndsb) & 63;
        g_dsb[k].b = *out, g_dsb[k].bits = d->lpwfxFormat->wBitsPerSample;
    }
    return r;
}
static void peak_of(const void* p, DWORD n, int bits) {
    const short* s = (const short*)p;
    LONG m = 0;
    if (bits == 8)   /* scaled to the 16-bit range */
        for (DWORD i = 0; i < n; i++) { LONG v = ((const uint8_t*)p)[i] - 128; v = (v < 0 ? -v : v) << 8; if (v > m) m = v; }
    else
        for (DWORD i = 0; i < n / 2; i++) { LONG v = s[i] < 0 ? -s[i] : s[i]; if (v > m) m = v; }
    for (LONG o = g_snd_peak; m > o && InterlockedCompareExchange(&g_snd_peak, m, o) != o; o = g_snd_peak) ;
}
static HRESULT WINAPI dsb_unlock(void* b, void* p1, DWORD n1, void* p2, DWORD n2) {
    int bits = 16;
    for (int k = 0; k < 64; k++) if (g_dsb[k].b == b) bits = g_dsb[k].bits;
    if (p1) peak_of(p1, n1, bits);
    if (p2) peak_of(p2, n2, bits);
    return g_dsb_unlock(b, p1, n1, p2, n2);
}
static void patch_slot(void** vt, int i, void* fn, void** old) {
    DWORD pr;
    if (vt[i] == fn) return;
    VirtualProtect(&vt[i], sizeof(void*), PAGE_READWRITE, &pr);
    *old = vt[i];
    vt[i] = fn;
    VirtualProtect(&vt[i], sizeof(void*), pr, &pr);
}
static void sound_hooks(void) {
    typedef HRESULT (WINAPI *dsc_t)(LPCGUID, LPDIRECTSOUND*, void*);
    HMODULE m = LoadLibraryA("dsound.dll");
    dsc_t create = m ? (dsc_t)GetProcAddress(m, "DirectSoundCreate") : NULL;
    LPDIRECTSOUND ds = NULL;
    LPDIRECTSOUNDBUFFER b = NULL;
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 22050, 22050 * 4, 4, 16, 0 };
    DSBUFFERDESC d = { sizeof d, DSBCAPS_LOCSOFTWARE, 32768, 0, &wf };
    if (!create || create(NULL, &ds, NULL) != DS_OK) { say("[sound] no DirectSound\n"); return; }
    patch_slot(*(void***)ds, 3, (void*)ds_create, (void**)&g_ds_create);
    if (g_ds_create(ds, &d, (void**)&b, NULL) == DS_OK) {
        patch_slot(*(void***)b, 19, (void*)dsb_unlock, (void**)&g_dsb_unlock);
        IDirectSoundBuffer_Release(b);
    }
    /* ds is kept: the vtables live in dsound.dll, which must stay loaded */
}


/* ---- the notes ------------------------------------------------------------- */
/* in_tick: started by the game's clock. The others are the main loop's own, a
 * dot's sound as it is painted: at the player's time, not the tempo's. */
typedef struct { LONGLONG at; LONG tick; int bug, speed; uint32_t what; char kind, in_tick; } note_t;
#define MAXNOTES 65536
static note_t g_notes[MAXNOTES];
static volatile LONG g_nnotes, g_ticks, g_nmidi, g_started;
static LONGLONG g_qpf, g_t0, g_tick_last;
static double g_tick_sum, g_tick_long, g_tick_max, g_tick_min = 1e9;
static UINT g_tick_ms;
static volatile DWORD g_tick_tid;

static LONGLONG now_q(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double ms_of(LONGLONG q) { return (double)q * 1000 / g_qpf; }

static void note_add(char kind, int bug, int speed, uint32_t what) {
    LONG k = InterlockedIncrement(&g_nnotes) - 1;
    if (k >= MAXNOTES) return;
    note_t n = { now_q(), g_ticks, bug, speed, what, kind, GetCurrentThreadId() == g_tick_tid };
    g_notes[k] = n;
}

typedef void (WINAPI *ail1_t)(uint32_t);
static ail1_t g_start_sample;
static void WINAPI st_AIL_start_sample(uint32_t s) {
    int bug = -1, speed = -1;
    uint32_t app = MEM32(GAME_APP);
    for (int i = 0; app && i < 4; i++) {
        uint32_t b = MEM32(app + APP_BUGZ + 4 * i);
        if (b && MEM32(b + BUG_SAMPLE) == s) bug = i, speed = (int)MEM32(b + BUG_SPEED);
    }
    InterlockedIncrement(&g_started);
    note_add('W', bug, speed, s);
    g_start_sample(s);
}

/* MIDI: the PC's device; without one, a silent one, as the notes are logged
 * either way. The game wants its volume set and read back. Muted runs open
 * no device: the audio session's mute does not reach Windows' synth. */
#define NO_MIDI ((HMIDIOUT)(UINT_PTR)0x4D494449)
static UINT WINAPI st_midiOutGetNumDevs(void) { UINT n = midiOutGetNumDevs(); return n ? n : 1; }
static MMRESULT WINAPI st_midiOutOpen(LPHMIDIOUT h, UINT dev, DWORD_PTR cb, DWORD_PTR inst, DWORD fl) {
    char mute[8] = "";
    GetEnvironmentVariableA("PCRECOMP_MUTE", mute, sizeof mute);
    int muted = mute[0] && mute[0] != '0';
    MMRESULT r = muted ? MMSYSERR_NODRIVER : midiOutOpen(h, dev, cb, inst, fl);
    if (r) *h = NO_MIDI;
    say("[midi] %s\n", !r ? "device open" : muted ? "muted: logged only" : "no device: logged only");
    return MMSYSERR_NOERROR;
}
static MMRESULT WINAPI st_midiOutShortMsg(HMIDIOUT h, DWORD m) {
    if ((m & 0xF0) == 0x90 && (m >> 16 & 0x7F)) { InterlockedIncrement(&g_nmidi); note_add('M', (int)(m & 15), -1, m); }
    if (g_present.muted && (m & 0xF0) == 0x90) return MMSYSERR_NOERROR;
    return h == NO_MIDI ? MMSYSERR_NOERROR : midiOutShortMsg(h, m);
}
/* The settings menu's Mute: the program's sound session; new MIDI notes stop above. */
static void set_mute(int on) { native32_session_mute(on); }
static MMRESULT WINAPI st_midiOutReset(HMIDIOUT h) { return h == NO_MIDI ? MMSYSERR_NOERROR : midiOutReset(h); }
static MMRESULT WINAPI st_midiOutClose(HMIDIOUT h) { return h == NO_MIDI ? MMSYSERR_NOERROR : midiOutClose(h); }
/* Its volume calls name device -1 (the mapper), which on today's Windows is
 * the whole program's level: left alone, the volume mixer's is the player's. */
static MMRESULT WINAPI st_midiOutGetVolume(HMIDIOUT h, LPDWORD v) { (void)h; *v = 0xFFFFFFFF; return MMSYSERR_NOERROR; }
static MMRESULT WINAPI st_midiOutSetVolume(HMIDIOUT h, DWORD v) { (void)h; (void)v; return MMSYSERR_NOERROR; }

/* The game's 31 ms timer, counted and timed on its way to the game.
 *
 * The tick shares the game's lists with the main loop and takes no lock: on
 * the one CPU of 1996 a tick, at the timer thread's top priority, was over
 * before the main loop ran again. Here native32's machine lock takes turns, so
 * the main loop cannot keep one out. The other way round, a tick in the middle
 * of the main loop's work, could always happen, and native32 lets one in at
 * every native call: the sweep of
 * finished samples (0x405330, the sound object's vtable slot 0x45D074) makes
 * several, and crashed when a tick emptied the slot it was reading. Those two
 * wait for each other, this lock always before the machine's. */
#define VT_SWEEP 0x45D074
static CRITICAL_SECTION g_sweep;
static HANDLE g_tick_thread;
void sub_00405330(void);
static void shim_sweep(void) {      /* the return address is the lifted function's */
    int n = mach_release();
    EnterCriticalSection(&g_sweep);
    mach_reacquire(n);
    sub_00405330();
    LeaveCriticalSection(&g_sweep);
}

static LPTIMECALLBACK g_game_tick;
static void CALLBACK tick(UINT id, UINT msg, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) {
    LONGLONG t = now_q();
    if (g_tick_last) {
        double d = ms_of(t - g_tick_last);
        g_tick_sum += d;
        if (d > g_tick_max) g_tick_max = d;
        if (d < g_tick_min) g_tick_min = d;
        if (d > 200) say("[timer] a tick %.0f ms late at %.2f s\n", d - g_tick_ms, ms_of(t - g_t0) / 1000);
    } else {
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_tick_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    }
    double gap = g_tick_last ? ms_of(t - g_tick_last) : 0;
    g_tick_last = t;
    g_tick_tid = GetCurrentThreadId();
    InterlockedIncrement(&g_ticks);
    EnterCriticalSection(&g_sweep);
    LONGLONG in = now_q();
    LONG n0 = g_started;
    g_game_tick(id, msg, user, a, b);   /* guest code: native32's trampoline */
    LeaveCriticalSection(&g_sweep);
    double wait = ms_of(in - t), ran = ms_of(now_q() - in);
    if (wait + ran > g_tick_long) g_tick_long = wait + ran;
    if (g_fps && (gap > g_tick_ms + 5 || wait > 2 || ran > 5))   /* where a late note comes from */
        say("[timer] tick %ld at %.3f s: %.1f ms after the last, waited %.2f for the sweep, ran %.2f, %ld notes\n",
            g_ticks, ms_of(t - g_t0) / 1000, gap, wait, ran, g_started - n0);
}
static MMRESULT WINAPI st_timeSetEvent(UINT ms, UINT res, LPTIMECALLBACK cb, DWORD_PTR user, UINT fl) {
    say("[timer] timeSetEvent %u ms, resolution %u\n", ms, res);
    if (g_game_tick) return timeSetEvent(ms, res, cb, user, fl);
    g_game_tick = cb;
    g_tick_ms = ms;
    return timeSetEvent(ms, res, tick, user, fl);
}

/* The tempo: a Bug at speed s crosses a dot in 8 / STEP_TABLE[s] ticks, so
 * its notes are whole multiples of that apart. For each pair of notes in a
 * row by one Bug at one speed: the measured time against the nearest
 * multiple. ponytail: an error over half a step would read as a smaller one,
 * which --notes' tick column shows. */
static void music_report(void) {
    static volatile LONG once;
    if (InterlockedExchange(&once, 1)) return;
    log_flush();
    LONG n = g_nnotes < MAXNOTES ? g_nnotes : MAXNOTES, ticks = g_ticks;
    int last[4] = { -1, -1, -1, -1 }, count[4] = { 0 }, pairs = 0, off = 0;
    double sum = 0, sq = 0, worst = 0, want_all = 0, got_all = 0;
    for (LONG i = 0; i < n; i++) {
        note_t* a = &g_notes[i];
        if (a->kind != 'W' || !a->in_tick || a->bug < 0 || a->speed < 0 || a->speed > 8) continue;
        count[a->bug]++;
        if (last[a->bug] >= 0 && g_notes[last[a->bug]].speed == a->speed) {
            note_t* p = &g_notes[last[a->bug]];
            double step = 8.0 / *(double*)(uintptr_t)(STEP_TABLE + 8 * a->speed) * g_tick_ms;
            double got = ms_of(a->at - p->at), k = floor(got / step + 0.5), want = k * step;
            /* a dot that is no whole number of ticks (speeds 3, 5, 7) is a tick early or late by the game's own sums */
            if (k >= 1 && got < 10000 && fmod(step, g_tick_ms) == 0) {
                double e = got - want;
                pairs++, sum += e, sq += e * e, want_all += want, got_all += got;
                if (fabs(e) > worst) worst = fabs(e);
                if (fabs(e) > g_tick_ms / 2.0) off++;
            }
        }
        last[a->bug] = (int)i;
    }
    printf("[music] %ld samples started, %ld MIDI notes; by Bug %d %d %d %d\n", g_started, g_nmidi,
           count[0], count[1], count[2], count[3]);
    if (ticks > 1)
        printf("[music] %ld ticks, asked %u ms: mean %.3f, min %.2f, max %.2f ms; the longest took %.2f ms\n", ticks, g_tick_ms,
               g_tick_sum / (ticks - 1), g_tick_min, g_tick_max, g_tick_long);
    if (pairs)
        printf("[music] %d intervals against the tempo: mean error %+.3f ms, rms %.3f, worst %.2f, %d over half a tick; "
               "rate %+.3f%%\n", pairs, sum / pairs, sqrt(sq / pairs), worst, off, (got_all / want_all - 1) * 100);
    if (g_notes_file[0]) {
        FILE* f = fopen(g_notes_file, "w");
        if (!f) { fprintf(stderr, "cannot write %s\n", g_notes_file); return; }
        fprintf(f, "ms,tick,kind,bug,speed,what,in_tick\n");
        for (LONG i = 0; i < n; i++)
            fprintf(f, "%.3f,%ld,%c,%d,%d,%08X,%d\n", ms_of(g_notes[i].at - g_t0), g_notes[i].tick, g_notes[i].kind,
                    g_notes[i].bug, g_notes[i].speed, g_notes[i].what, g_notes[i].in_tick);
        fclose(f);
    }
    fflush(stdout);
}
static void WINAPI st_ExitProcess(UINT code) { music_report(); fflush(NULL); ExitProcess(code); }

/* The game's two fonts, for this process only: loaded for the session, they
 * outlive a crash and keep their files from being deleted. The game asks for
 * them by name (CreateFontIndirectA), never lists fonts, and sends no
 * WM_FONTCHANGE. */
static int WINAPI st_AddFontResourceA(LPCSTR f) {
    int n = AddFontResourceExA(f, FR_PRIVATE, 0);
    if (g_fps || !n) say("[font] %s: %d\n", f, n);
    return n;
}
static BOOL WINAPI st_RemoveFontResourceA(LPCSTR f) { return RemoveFontResourceExA(f, FR_PRIVATE, 0); }

/* ---- files ----------------------------------------------------------------
 * The game keeps Simtunes.ini in the Windows folder: here it is the host's,
 * beside the work copy. */
static DWORD WINAPI st_GetPrivateProfileStringA(LPCSTR s, LPCSTR k, LPCSTR d, LPSTR o, DWORD n, LPCSTR f) {
    (void)f; return GetPrivateProfileStringA(s, k, d, o, n, g_ini);
}
static BOOL WINAPI st_WritePrivateProfileStringA(LPCSTR s, LPCSTR k, LPCSTR v, LPCSTR f) {
    (void)f; return WritePrivateProfileStringA(s, k, v, g_ini);
}
/* The game's folder is its CD-ROM as far as it can tell. */
static UINT WINAPI st_GetDriveTypeA(LPCSTR root) {
    UINT r = GetDriveTypeA(root);
    say("[drive] %s -> %u\n", root ? root : "(current)", r);
    return r;
}

/* ---- the window and the mouse ----------------------------------------------
 * The game takes its window for the whole 640x480 screen. The presenter owns
 * the real window and hands over mouse messages in frame pixels; the cursor
 * the game reads is where its last one was (or where a script put it), so the
 * player's own pointer is never read raw, moved or confined. */
static HWND g_wnd;
static WNDPROC g_game_proc;
static volatile LONG g_cur_x = 320, g_cur_y = 240;

static HWND WINAPI st_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD st, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE hi, LPVOID p) {
    HWND r = CreateWindowExA(ex & ~WS_EX_TOPMOST, cls, name, st, x, y, w, h, parent, menu, hi, p);
    say("[window] %s %dx%d at %d,%d style %08lX -> %p\n", name ? name : "", w, h, x, y, st, (void*)r);
    if (r && !g_wnd) g_wnd = r;
    return r;
}
static BOOL WINAPI st_GetCursorPos(LPPOINT p) { p->x = g_cur_x; p->y = g_cur_y; return TRUE; }
static BOOL WINAPI st_SetCursorPos(int x, int y) { g_cur_x = x; g_cur_y = y; return TRUE; }
static BOOL WINAPI st_ClipCursor(const RECT* r) { (void)r; return TRUE; }
static BOOL WINAPI st_ClientToScreen(HWND h, LPPOINT p) { return h == g_wnd ? TRUE : ClientToScreen(h, p); }
static BOOL WINAPI st_GetClientRect(HWND h, LPRECT r) {
    if (h == g_wnd) { SetRect(r, 0, 0, 640, 480); return TRUE; }
    return GetClientRect(h, r);
}
static BOOL WINAPI st_GetWindowRect(HWND h, LPRECT r) {
    if (h == g_wnd) { SetRect(r, 0, 0, 640, 480); return TRUE; }
    return GetWindowRect(h, r);
}
static BOOL WINAPI st_SetWindowPos(HWND h, HWND after, int x, int y, int w, int hh, UINT f) {
    return h == g_wnd ? TRUE : SetWindowPos(h, after, x, y, w, hh, f);
}
static int WINAPI st_GetSystemMetrics(int i) {
    return i == SM_CXSCREEN ? 640 : i == SM_CYSCREEN ? 480 : GetSystemMetrics(i);
}
/* The game counts its cursor hidden all the time it is in front. Left to
 * Windows that hides it over the title bar and the menus too, so the count is
 * kept here and the cursor hidden over the picture only. */
static volatile LONG g_cursor;
static int WINAPI st_ShowCursor(BOOL on) { return (int)(on ? InterlockedIncrement(&g_cursor) : InterlockedDecrement(&g_cursor)); }
static HCURSOR WINAPI st_SetCursor(HCURSOR c) { return c; }
static void picture(present_rect* r) {   /* where it is in the client area */
    present_frame f = { NULL, 640, 480, 8, 640, NULL, 0, 0 };
    int w, h;
    present_client(&w, &h);
    present_fit(w, h, &f, g_present.scale, r);
}
static volatile LONG g_keydown[256];   /* by the messages: the keyboard's, the pad's or a script's */
/* Under the presenter's procedure. */
static LRESULT CALLBACK game_side(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_MOUSEWHEEL)
        g_cur_x = (short)LOWORD(lp), g_cur_y = (short)HIWORD(lp);
    if (g_fps && (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP)) say("[mouse] %s at %ld,%ld\n", m == WM_LBUTTONDOWN ? "down" : "up", g_cur_x, g_cur_y);
    if (m == WM_SIZE) lp = MAKELPARAM(640, 480);
    if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) g_keydown[wp & 255] = 1;
    if (m == WM_KEYUP || m == WM_SYSKEYUP) g_keydown[wp & 255] = 0;
    if (m == WM_KILLFOCUS) for (int i = 0; i < 256; i++) g_keydown[i] = 0;
    LRESULT r = CallWindowProcA(g_game_proc, h, m, wp, lp);
    if (m == WM_SETCURSOR) {
        present_rect d;
        POINT p;
        RECT in;
        if (LOWORD(lp) != HTCLIENT) return DefWindowProcA(h, m, wp, lp);
        picture(&d);
        SetRect(&in, d.left, d.top, d.right, d.bottom);
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        SetCursor(g_cursor < 0 && PtInRect(&in, p) ? NULL : LoadCursor(NULL, IDC_ARROW));
        return TRUE;
    }
    return r;
}
/* The presenter has just taken the window. The first time it opens at a whole
 * multiple of 640x480, the largest that fits; --classic, at the game's size. */
static void window_taken(void) {
    char at[64];
    g_game_proc = (WNDPROC)present_swap_game_proc((void*)game_side);
    if (!g_classic) present_pad_keys(k_pad_ini);
    present_ini_get(present_title.section, "window", "", at, sizeof at);
    if (at[0] || g_present.fullscreen) return;
    MONITORINFO mi = { sizeof mi };
    int k = 1;
    GetMonitorInfoA(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
    for (RECT r; !g_classic; k++) {
        SetRect(&r, 0, 0, 640 * (k + 1), 480 * (k + 1));
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        if (r.right - r.left > mi.rcWork.right - mi.rcWork.left || r.bottom - r.top > mi.rcWork.bottom - mi.rcWork.top) break;
    }
    present_resize(640 * k, 480 * k);
}
static BOOL WINAPI st_PeekMessageA(LPMSG m, HWND w, UINT lo, UINT hi, UINT rm) {
    for (;;) {
        if (softdd_flush() && !g_game_proc) window_taken();
        BOOL r = PeekMessageA(m, w, lo, hi, rm);
        if (r && (rm & PM_REMOVE) && !softdd_headless && present_takes_message(m)) {
            TranslateMessage(m);
            DispatchMessageA(m);
            continue;
        }
        /* The game's wait loops spin on PeekMessage: a breath when it is empty. */
        if (!r) Sleep(1);
        return r;
    }
}

static SHORT WINAPI st_GetAsyncKeyState(int vk) { return vk >= 0 && vk < 256 && g_keydown[vk] ? (SHORT)0x8000 : 0; }

static HRESULT WINAPI st_DirectDrawCreate(GUID* g, void** out, IUnknown* u) { (void)g; (void)u; return softdd_create(out); }

/* ---- diagnostics ------------------------------------------------------------ */
void recomp_not_lifted(uint32_t va) {
    fprintf(stderr, "\n[not-lifted] sub_%08X  (called from 0x%08X)\n", va, g_cur_func);
    recomp_dump_trace("not-lifted");
    native32_dump_icalls(8);
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 2);
}

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    static volatile LONG once;
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    HMODULE hm;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;
    /* A fault inside a DLL is its own business first (drivers probe with __try). */
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &hm) && hm != GetModuleHandleA(NULL))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&once, 1)) { Sleep(5000); TerminateProcess(GetCurrentProcess(), 3); }
    fprintf(stderr, "\n=== fault 0x%08lX at %p, thread %lu ===\n", r->ExceptionCode, r->ExceptionAddress,
            GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        uint32_t at = (uint32_t)r->ExceptionInformation[1];
        fprintf(stderr, "  %s of 0x%08X\n", r->ExceptionInformation[0] == 0 ? "read" :
                r->ExceptionInformation[0] == 1 ? "write" : "execute", at);
    }
    fprintf(stderr, "  in lifted sub_%08X, last native call %s\n", g_cur_func, g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    music_report();
    recomp_trace_flush();
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}


/* Where a thread is: the module it runs in and the lifted functions whose
 * return addresses are on its stack, innermost first. */
static HANDLE g_main_thread;
static void where(const char* who, HANDLE t) {
    CONTEXT c = { CONTEXT_CONTROL };
    MEMORY_BASIC_INFORMATION mi;
    HMODULE m = NULL;
    char mod[MAX_PATH] = "?";
    uint32_t lo = (uint32_t)(uintptr_t)GetModuleHandleA(NULL), hi = lo + ((IMAGE_NT_HEADERS32*)(uintptr_t)(lo + MEM32(lo + 0x3C)))->OptionalHeader.SizeOfImage;
    if (!t || SuspendThread(t) == (DWORD)-1) return;
    if (GetThreadContext(t, &c) && VirtualQuery((void*)(uintptr_t)c.Esp, &mi, sizeof mi)) {
        static uint32_t found[4000];
        int nf = 0;
        uint32_t end = (uint32_t)(uintptr_t)mi.BaseAddress + (uint32_t)mi.RegionSize;
        for (uint32_t p = c.Esp; p < end && nf < 4000; p += 4) if (MEM32(p) > lo && MEM32(p) < hi) found[nf++] = MEM32(p);
        ResumeThread(t);
        if (GetModuleHandleExA(6, (LPCSTR)(uintptr_t)c.Eip, &m)) GetModuleBaseNameA(GetCurrentProcess(), m, mod, sizeof mod);
        fprintf(stderr, "[where] %s: %s+0x%lX;", who, mod, c.Eip - (uint32_t)(uintptr_t)m);
        for (int i = 0, shown = 0; i < nf && shown < 16; i++) {
            uint32_t va = 0, best = 0;
            for (uint32_t k = 0; k < recomp_dispatch_count; k++) {
                uint32_t f = (uint32_t)(uintptr_t)recomp_dispatch_table[k].func;
                if (f <= found[i] && f > best) best = f, va = recomp_dispatch_table[k].address;
            }
            if (best && found[i] - best < 0x20000) fprintf(stderr, " sub_%08X+%X", va, found[i] - best), shown++;
        }
        fprintf(stderr, "\n");
    } else ResumeThread(t);
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    Sleep(g_watchdog_s * 1000);
    fprintf(stderr, "\n[watchdog] %lu s: in sub_%08X, last native call %s, %u indirect calls, %ld draws, screen %d\n",
            g_watchdog_s, g_cur_func, g_cur_import, g_icall_count, softdd_frames,
            MEM32(GAME_APP) ? (int)MEM32(MEM32(GAME_APP) + APP_MODE) : -99);
    where("main", g_main_thread);
    where("tick", g_tick_thread);
    music_report();
    recomp_trace_flush();
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

static DWORD WINAPI fps_thread(LPVOID unused) {
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (LONG last = 0, ln = 0;;) {
        /* A thread that shares nothing with the game: late here is the machine. */
        for (int i = 0; i < 100; i++) {
            LONGLONG t = now_q();
            Sleep(50);
            double d = ms_of(now_q() - t);
            if (d > 200) say("[machine] a 50 ms sleep took %.0f ms at %.2f s\n", d, ms_of(now_q() - g_t0) / 1000);
        }
        LONG now = softdd_frames, nn = g_nnotes;
        say("[5s] %ld draws, %ld notes, peak %ld, screen %d\n", now - last, nn - ln, InterlockedExchange(&g_snd_peak, 0),
               MEM32(GAME_APP) ? (int)MEM32(MEM32(GAME_APP) + APP_MODE) : -99);
        last = now, ln = nn;
    }
}

/* ---- the script: what a player does, at set times ---------------------------
 *   --click X,Y@S         a left click (--rclick: right)
 *   --move X,Y@S          the pointer moved
 *   --drag X,Y,X2,Y2@S    the left button held along a line, over half a second
 *   --key VK@S            a key, 100 ms (0x100 + VK: with Ctrl)
 *   --shot S FILE.bmp     the game's own screen surface
 *   --size W,H@S          the window's client area (a wide or odd one has bars)
 *   --play                clicks through the movie and the main menu first; S
 *                         then counts from the painting screen
 *   --menu                the same, but stops at the main menu, or the tutorial (a first run's)
 * Posted to the window, with the state GetCursorPos and GetAsyncKeyState read.
 * X,Y are the game's own pixels: with the presenter's window they are posted
 * where it shows them, and go through its mouse mapping like a player's. */
enum { IN_KEY, IN_CLICK, IN_RCLICK, IN_MOVE, IN_DRAG, IN_SHOT, IN_SIZE };
typedef struct { int kind, x, y, x2, y2; double at; const char* file; } input_t;
static input_t g_in[512];
static int g_play;

static int by_time(const void* a, const void* b) {
    double x = ((const input_t*)a)->at, y = ((const input_t*)b)->at;
    return x < y ? -1 : x > y;
}
static int add_input(int kind, const char* a) {
    input_t e = { kind };
    int ok = g_nin < 512 && (kind == IN_KEY ? sscanf(a, "%i@%lf", &e.x, &e.at) == 2
           : kind == IN_DRAG ? sscanf(a, "%d,%d,%d,%d@%lf", &e.x, &e.y, &e.x2, &e.y2, &e.at) == 5
           : sscanf(a, "%d,%d@%lf", &e.x, &e.y, &e.at) == 3);
    if (ok) g_in[g_nin++] = e;
    else fprintf(stderr, "bad script argument: %s\n", a);
    return ok;
}
static void mouse(UINT m, int x, int y) {
    WPARAM b = (g_keydown[VK_LBUTTON] ? MK_LBUTTON : 0) | (g_keydown[VK_RBUTTON] ? MK_RBUTTON : 0);
    if (g_game_proc) {
        present_rect r;
        picture(&r);
        x = r.left + (2 * x + 1) * (r.right - r.left) / (2 * 640);
        y = r.top + (2 * y + 1) * (r.bottom - r.top) / (2 * 480);
    } else g_cur_x = x, g_cur_y = y;
    if (g_wnd) PostMessageA(g_wnd, m, b, MAKELPARAM(x, y));
}
static void button(int vk, UINT m, int x, int y, int down) { g_keydown[vk] = down; mouse(m, x, y); }
static int game_mode(void) { return MEM32(GAME_APP) ? (int)MEM32(MEM32(GAME_APP) + APP_MODE) : -99; }
static void click_once(int x, int y) {
    mouse(WM_MOUSEMOVE, x, y);
    Sleep(60);
    button(VK_LBUTTON, WM_LBUTTONDOWN, x, y, 1);
    Sleep(100);
    button(VK_LBUTTON, WM_LBUTTONUP, x, y, 0);
}
static DWORD WINAPI input_thread(LPVOID unused) {
    (void)unused;
    if (g_play) {
        int m;
        while ((m = game_mode()) != 0 && !(g_play == 2 && (m == 1 || m == 11))) {
            Sleep(1500);
            if (game_mode() != m || !softdd_frames) continue;
            if (m == -1) click_once(320, 400);        /* the movie */
            else if (m == 1) click_once(320, 100);    /* Play SimTunes */
            else if (m == 11) click_once(560, 121);   /* the tutorial's Exit: a first run starts in it */
        }
        Sleep(g_play == 2 ? 4000 : 1000);        /* the menu fades in and takes no click before */
        g_t0 = now_q();
        say("[input] %s; the script starts\n", m == 11 ? "tutorial" : m == 1 ? "main menu" : "painting screen");
    }
    for (int i = 0; i < g_nin; i++) {
        input_t* e = &g_in[i];
        double wait = e->at * 1000 - ms_of(now_q() - g_t0);
        if (wait > 0) Sleep((DWORD)wait);
        if (e->kind == IN_SHOT) { softdd_shot(e->file); continue; }
        say("[input] %s %d,%d at %.2f s\n", e->kind == IN_KEY ? "key" : e->kind == IN_MOVE ? "move" :
               e->kind == IN_DRAG ? "drag" : e->kind == IN_SIZE ? "size" : "click", e->x, e->y, ms_of(now_q() - g_t0) / 1000);
        if (e->kind == IN_KEY) {
            LPARAM lp = 1 | (LPARAM)MapVirtualKeyA(e->x, 0) << 16;
            int vk = e->x & 255, ctrl = e->x & 0x100;
            if (ctrl) g_keydown[VK_CONTROL] = 1, PostMessageA(g_wnd, WM_KEYDOWN, VK_CONTROL, 0x1D0001);
            g_keydown[vk] = 1;
            PostMessageA(g_wnd, WM_KEYDOWN, vk, lp);
            Sleep(100);
            g_keydown[vk] = 0;
            PostMessageA(g_wnd, WM_KEYUP, vk, lp | 0xC0000000);
            if (ctrl) g_keydown[VK_CONTROL] = 0, PostMessageA(g_wnd, WM_KEYUP, VK_CONTROL, 0xC01D0001);
            continue;
        }
        if (e->kind == IN_SIZE) {
            present_rect r;
            present_resize(e->x, e->y);
            Sleep(200);
            picture(&r);
            say("[input] picture %d,%d %dx%d, %s\n", r.left, r.top, r.right - r.left, r.bottom - r.top, present_scale_name(g_present.scale));
            continue;
        }
        mouse(WM_MOUSEMOVE, e->x, e->y);
        Sleep(60);
        if (g_cur_x != e->x || g_cur_y != e->y) say("[input] MISSED: the pointer is at %ld,%ld\n", g_cur_x, g_cur_y);
        if (e->kind == IN_MOVE) continue;
        int r = e->kind == IN_RCLICK, x = e->x, y = e->y;
        button(r ? VK_RBUTTON : VK_LBUTTON, r ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, x, y, 1);
        for (int k = 1; e->kind == IN_DRAG && k <= 25; k++) {
            Sleep(20);
            mouse(WM_MOUSEMOVE, x = e->x + (e->x2 - e->x) * k / 25, y = e->y + (e->y2 - e->y) * k / 25);
        }
        Sleep(100);
        button(r ? VK_RBUTTON : VK_LBUTTON, r ? WM_RBUTTONUP : WM_LBUTTONUP, x, y, 0);
    }
    return 0;
}

static int host_main(int argc, char** argv) {
    const char *game = "game", *ini = "SimTunes-settings.ini";
    char tune[MAX_PATH] = "";
    int run = 0;
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless") && (rc = native32_headless()) >= 0) return rc;
    }
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--classic")) g_classic = 1;
    if (g_classic) present_title.section = "classic", present_title.scale = PRESENT_INTEGER;   /* settings of its own */
    present_load_settings();
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        int more = i + 1 < argc, n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (present_arg(argc, argv, &i)) continue;
        if (!strcmp(a, "--run")) run = 1;
        else if (!strcmp(a, "--classic")) ;   /* above */
        else if (!strcmp(a, "--headless")) softdd_headless = 1;
        else if (!strcmp(a, "--game") && more) game = argv[++i];
        else if (!strcmp(a, "--ini") && more) ini = argv[++i];
        else if (!strcmp(a, "--watchdog") && more) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--fps")) g_fps = 1;
        else if (!strcmp(a, "--notes") && more) GetFullPathNameA(argv[++i], MAX_PATH, g_notes_file, NULL);
        else if (!strcmp(a, "--shot") && i + 2 < argc && g_nin < 512) {
            char full[MAX_PATH];
            GetFullPathNameA(argv[i + 2], MAX_PATH, full, NULL);
            input_t e = { IN_SHOT, 0, 0, 0, 0, atof(argv[i + 1]), _strdup(full) };
            g_in[g_nin++] = e;
            i += 2;
        }
        else if (!strcmp(a, "--key") && more) { if (!add_input(IN_KEY, argv[++i])) return 1; }
        else if (!strcmp(a, "--click") && more) { if (!add_input(IN_CLICK, argv[++i])) return 1; }
        else if (!strcmp(a, "--rclick") && more) { if (!add_input(IN_RCLICK, argv[++i])) return 1; }
        else if (!strcmp(a, "--move") && more) { if (!add_input(IN_MOVE, argv[++i])) return 1; }
        else if (!strcmp(a, "--drag") && more) { if (!add_input(IN_DRAG, argv[++i])) return 1; }
        else if (!strcmp(a, "--size") && more) { if (!add_input(IN_SIZE, argv[++i])) return 1; }
        else if (!strcmp(a, "--play")) g_play = 1;
        else if (!strcmp(a, "--menu")) g_play = 2;
        else if (!strcmp(a, "--tune") && more) GetFullPathNameA(argv[++i], MAX_PATH, tune, NULL);
        else if (!strcmp(a, "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(a, "--callbacks")) native32_trace_callbacks = 1;
        else {
            printf("usage: simtunes --run [--game game] [--tune FILE.TUN] [--ini FILE] [--headless] [--watchdog S] [--fps] [--notes FILE.csv]\n"
                   "       [--play | --menu] [--click X,Y@S] [--rclick X,Y@S] [--move X,Y@S] [--drag X,Y,X2,Y2@S] [--key VK@S] [--shot S FILE.bmp]\n"
                   "       [--classic] [--scale NAME] [--look natural|vivid] [--fullscreen] [--windowed] [--no-pad] [--size W,H@S] [--native-trace] [--callbacks]\n");
            recomp_trace_help();
            return !strcmp(a, "--help") || !strcmp(a, "-h") ? 0 : 1;
        }
    }
    char exe_full[MAX_PATH], line[2 * MAX_PATH + 32];
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpf = f.QuadPart;
    g_t0 = now_q();
    GetFullPathNameA(game, MAX_PATH, g_game_dir, NULL);
    GetFullPathNameA(ini, MAX_PATH, g_ini, NULL);
    _snprintf(exe_full, sizeof exe_full - 1, "%s\\" EXE_NAME, g_game_dir);
    exe_full[sizeof exe_full - 1] = 0;
    native32_hold_image(exe_full, EXE_BASE);

    native32_init();
    softdd_presenter = !softdd_headless;
    if (!softdd_headless) present_dpi_aware();
    sound_hooks();
    if (g_present.muted) set_mute(1);

    SetDllDirectoryA(g_game_dir);   /* mss32.dll and smackw32.dll sit beside the game */
    HMODULE mss = LoadLibraryA("mss32.dll");
    g_start_sample = mss ? (ail1_t)GetProcAddress(mss, "_AIL_start_sample@4") : NULL;
    if (!g_start_sample) { fprintf(stderr, "no mss32.dll in %s\n", g_game_dir); return 1; }

    static const struct { const char* name; void* fn; } redir[] = {
        { "DirectDrawCreate", (void*)st_DirectDrawCreate },
        { "_SmackBufferBlit@32", (void*)st_SmackBufferBlit },
        { "MessageBoxA", (void*)st_MessageBoxA }, { "OutputDebugStringA", (void*)st_OutputDebugStringA },
        { "_AIL_start_sample@4", (void*)st_AIL_start_sample },
        { "midiOutGetNumDevs", (void*)st_midiOutGetNumDevs }, { "midiOutOpen", (void*)st_midiOutOpen },
        { "midiOutShortMsg", (void*)st_midiOutShortMsg }, { "midiOutReset", (void*)st_midiOutReset },
        { "midiOutClose", (void*)st_midiOutClose }, { "midiOutGetVolume", (void*)st_midiOutGetVolume },
        { "midiOutSetVolume", (void*)st_midiOutSetVolume }, { "timeSetEvent", (void*)st_timeSetEvent },
        { "ExitProcess", (void*)st_ExitProcess }, { "GetDriveTypeA", (void*)st_GetDriveTypeA },
        { "GetPrivateProfileStringA", (void*)st_GetPrivateProfileStringA },
        { "WritePrivateProfileStringA", (void*)st_WritePrivateProfileStringA },
        { "CreateWindowExA", (void*)st_CreateWindowExA }, { "GetCursorPos", (void*)st_GetCursorPos },
        { "SetCursorPos", (void*)st_SetCursorPos }, { "ClipCursor", (void*)st_ClipCursor },
        { "ClientToScreen", (void*)st_ClientToScreen }, { "GetClientRect", (void*)st_GetClientRect },
        { "GetWindowRect", (void*)st_GetWindowRect }, { "SetWindowPos", (void*)st_SetWindowPos },
        { "GetSystemMetrics", (void*)st_GetSystemMetrics }, { "PeekMessageA", (void*)st_PeekMessageA },
        { "GetAsyncKeyState", (void*)st_GetAsyncKeyState }, { "ShowCursor", (void*)st_ShowCursor },
        { "SetCursor", (void*)st_SetCursor },
        { "AddFontResourceA", (void*)st_AddFontResourceA }, { "RemoveFontResourceA", (void*)st_RemoveFontResourceA },
    };
    for (int i = 0; i < (int)(sizeof redir / sizeof redir[0]); i++) native32_redirect(redir[i].name, redir[i].fn);
    /* A 256-colour display: the game fills the first and last ten colours of
     * its palette from the system's. */
    native32_palette_device();
    _snprintf(line, sizeof line - 1, "\"%s\\" EXE_NAME "\"%s%s", g_game_dir, tune[0] ? " " : "", tune);
    line[sizeof line - 1] = 0;
    native32_set_command_line(line);
    AddVectoredExceptionHandler(0, crash);
    printf("SimTunes recomp host: %u lifted functions, %s\n", recomp_dispatch_count, exe_full);
    if (!native32_modules_map(g_game_dir, g_game_dir, g_mods, 1)) {
        fprintf(stderr, "cannot map %s\n", exe_full);
        return 1;
    }
    static native32_shim_t shims[] = { { "simtunes_sweep", shim_sweep } };
    int missing = native32_modules_bind(shims, 1);
    if (missing) fprintf(stderr, "warning: %d imports unresolved\n", missing);
    if (MEM32(VT_SWEEP) != 0x405330) { fprintf(stderr, "not the SIMTUNES.EXE this was built from\n"); return 1; }
    DWORD old;
    uint32_t native32_shim_va(const char* name);   /* native32.c */
    VirtualProtect((void*)VT_SWEEP, 4, PAGE_READWRITE, &old);
    MEM32(VT_SWEEP) = native32_shim_va("simtunes_sweep");
    if (!MEM32(VT_SWEEP)) return 1;
    InitializeCriticalSection(&g_sweep);
    CloseHandle(CreateThread(NULL, 0, log_thread, NULL, 0, NULL));
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(uintptr_t)(EXE_BASE + MEM32(EXE_BASE + 0x3C));
    uint32_t entry = EXE_BASE + nt->OptionalHeader.AddressOfEntryPoint;
    if (!run) {
        printf("(dry run: mapped and bound; --run enters 0x%08X)\n", entry);
        return missing ? 1 : 0;
    }
    if (!SetCurrentDirectoryA(g_game_dir)) { fprintf(stderr, "cannot enter %s\n", g_game_dir); return 1; }
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_fps) CloseHandle(CreateThread(NULL, 0, fps_thread, NULL, 0, NULL));
    if (g_nin || g_play) {
        qsort(g_in, g_nin, sizeof g_in[0], by_time);
        CloseHandle(CreateThread(NULL, 0, input_thread, NULL, 0, NULL));
    }
    if (!native32_attach_imports(EXE_BASE)) return 1;
    native32_call_guest(entry, 0, NULL);
    printf("entry returned eax=%08X\n", g_eax);
    music_report();
    return (int)g_eax;
}

/* Lifted code runs on the host's C stack and nests deeply, so it gets 16 MB on
 * a thread of its own; the first thread is linked with 256 KB (CMakeLists.txt)
 * so its stack fits below the image (native32_hold_image). */
static int g_argc;
static char** g_argv;
static DWORD WINAPI host_thread(LPVOID unused) { (void)unused; return (DWORD)host_main(g_argc, g_argv); }

int main(int argc, char** argv) {
    DWORD code = 1;
    g_argc = argc;
    g_argv = argv;
    HANDLE t = CreateThread(NULL, 16u << 20, host_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 1;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    return (int)code;
}
