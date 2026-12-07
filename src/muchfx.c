
// *****************************************
//  muchfx Plug-in
//  Copyright (C) 1998-1999, Marc S. Ressl
//	Copyright (C) 2003, Nehal Mistry
//
//  See dsp_muchfx.txt for more information
//
//  0.9903 (2026 fix): robustness fixes for Winamp 5.66x and WACUP on
//  Windows 10/11.  Every change is marked "2026:" and listed under
//  "Changes in 0.9903" in dsp_muchfx.txt.
//  0.9905: selectable skins (classic, fusion, modern); changes marked
//  "0.9905:".
// *****************************************

#define PROGRAMNAME "muchfx 0.9905 (2026 fix)"

// 2026: ANSI build on purpose (all strings below are char *), XP+ APIs.
#undef UNICODE
#undef _UNICODE
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif

#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "dsp.h"
#include "dspold.h"
#include "resource.h"   // includes the definitions for the resources
#include "guard.h"

// 2026: the old "_DllMainCRTStartup returns TRUE" stub was removed: with a
// modern compiler it replaced the C runtime start-up code, so the CRT that
// sprintf/fopen/calloc rely on was never initialised.  DllMain is below.

// 2026: Winamp IPC used to find the settings directory
#define WM_WA_IPC				WM_USER
#define IPC_GETINIDIRECTORY		335		// returns char *  (Winamp 5.11+)
#define IPC_GETINIDIRECTORYW	1335	// returns wchar_t * (Winamp 5.58+)

// 2026: private messages for the stacker window
#define WM_MFX_PLUGINCRASH		(WM_APP + 1)	// a hosted plug-in faulted
#define WM_MFX_SHOWFAILURES		(WM_APP + 2)	// plug-ins skipped at start-up

#define MAX_MODULES_PER_LIB		64		// 2026: getModule() loop limit

// Variables
static HINSTANCE g_hInst;				// 2026: this DLL (from DllMain)
static char g_dllFile[MAX_PATH];		// 2026: full path of this DLL
static char plugindir[MAX_PATH];
static char inidir[MAX_PATH];			// 2026: Winamp settings dir (or plugindir)
static char plugin_ini[MAX_PATH];
static char legacy_ini[MAX_PATH];		// 2026: old location, read-only fallback
static char cache_pic[MAX_PATH];
static char setdir[MAX_PATH];			// 0.9905: folder of plugin.ini (settings folder)

static HWND hwndWinamp = NULL;			// 2026: Winamp main window (validated)
static HMODULE selfPin = NULL;			// 2026: extra reference held by the UI thread
static HANDLE uiReady = NULL;			// 2026: set when the UI thread is up
static BOOL closedUp = TRUE;			// 2026: closeup() already done
static char *startupFailures = NULL;	// 2026: text shown after start-up

static CRITICAL_SECTION chainLock;		// 2026: protects modlist against the playback thread
static CRITICAL_SECTION logLock;

static HWND mainDialog = NULL;
static HANDLE mainThreadHandle = NULL;
static DWORD mainThreadId = 0;
static HACCEL mainAccel;

static POINT clickPoint;
static RECT clickWin;
static POINT clickDim;

static RECT clickWinamp;
static RECT clickMuch;

static RECT muchrect;

static HBITMAP hbmpSource;				// current skin bitmap (never drawn into)
static HBRUSH hBrush1;					// list background of the current skin
static HBRUSH hBrush2;					// selection bar of the current skin
static HFONT hFont;

// 0.9905: skins.  All skin bitmaps share one sprite layout (283 x 174, see
// docs/TECHNICAL.md); what differs per skin is listed here.  The colours of
// "classic" and "fusion" are the ones their bitmaps carried (pixels 13,21 /
// 270,156 / 266,156), so those two look exactly as before.  "custom" is an
// external dsp_muchfx_skin.bmp (optional colours in dsp_muchfx_skin.ini).
struct skindef {
	const char *key;		// value of "skin" in plugin.ini
	const char *menu;		// text in the Skin menu
	int bitmap;				// bitmap resource
	BOOL fillList;			// TRUE: empty/unselected rows painted in listBg,
							// FALSE: the bitmap's own display shows through
	COLORREF listBg;		// list background (fillList only)
	COLORREF selBg;			// selection bar
	COLORREF text;			// entry switched on
	COLORREF textSel;		// entry in the selection bar
	COLORREF textOff;		// entry switched off (unticked)
	COLORREF textBad;		// [crashed] / [not loaded]
};

#define SKIN_W			283		// size of every skin bitmap
#define SKIN_H			174
#define SKIN_CLASSIC	0
#define SKIN_BUILTIN	3		// classic, fusion, modern (bitmap resources)
#define SKIN_CUSTOM		3		// external file
#define SKIN_COUNT		4

#define CUSTOM_BMP		"dsp_muchfx_skin.bmp"
#define CUSTOM_INI		"dsp_muchfx_skin.ini"

static const struct skindef skinTab[SKIN_BUILTIN] = {
	{ "classic", "&Classic", IDB_BITMAP, TRUE,
		RGB(0, 0, 0), RGB(49, 49, 74),
		RGB(0, 255, 0), RGB(0, 255, 0), RGB(0, 255, 0), RGB(0, 255, 0) },
	{ "fusion", "&Fusion", IDB_BITMAP_FUSION, TRUE,
		RGB(0, 0, 0), RGB(49, 49, 49),
		RGB(247, 123, 8), RGB(247, 123, 8), RGB(247, 123, 8), RGB(247, 123, 8) },
	{ "modern", "&Modern", IDB_BITMAP_MODERN, FALSE,
		RGB(28, 61, 125), RGB(96, 130, 196),
		RGB(196, 216, 255), RGB(255, 255, 255), RGB(138, 162, 210), RGB(255, 168, 160) },
};

// custom skin: defaults (classic colours) until its .ini says otherwise
static const struct skindef customDefaults = { "custom", "C&ustom (" CUSTOM_BMP ")", 0, TRUE,
		RGB(0, 0, 0), RGB(49, 49, 74),
		RGB(0, 255, 0), RGB(0, 255, 0), RGB(0, 255, 0), RGB(0, 255, 0) };
static struct skindef customDef;		// set by load_skin(SKIN_CUSTOM)

static int skinCur = SKIN_CLASSIC;

// one Skin menu id per skin (resource.h)
typedef char skin_ids_match[(IDM_SKIN_LAST - IDM_SKIN_FIRST + 1 == SKIN_COUNT) ? 1 : -1];

static BOOL windowshademode = FALSE;
static BOOL windowfocus = TRUE;
static BOOL windowmove = FALSE;
static int windowdocked = 0;

static BOOL scrollenable = FALSE;
static BOOL scrollbarenable = FALSE;

static BOOL buttonpress;
static int buttonnum;

static BOOL windowEnable;

static int scrollstart = 0;
static int scrollindex = -1;
static int scrollcount = 0;

static HHOOK dragHook;

// 0.9904: modify_samples work buffers (used under chainLock)
static char *chainBuf = NULL;		// private work buffer
static size_t chainCap = 0;			// bytes
static char *carryBuf = NULL;		// output that did not fit last time
static size_t carryCap = 0;			// bytes
static size_t carryLen = 0;			// bytes
static int carryBps, carryNch, carrySrate;

// Types
struct modlisttype {
	int dllType;			// 1 = Winamp 1.x module, 2 = Winamp 2.x/5.x module

	char *dllPath;			// file name, relative to plugindir
	int dllModule;
	BOOL dllModuleEn;
	HINSTANCE dllInst;

	HANDLE configThreadHandle;
	DWORD configThreadId;

	union modtypeunion
	{
		winampDSPModule1 *v1;
		winampDSPModule  *v2;
	} module;

	// 2026: new fields
	char description[256];	// private copy, painted even if the plug-in dies
	volatile LONG ready;	// 1 = modify_samples may call it (changed under chainLock)
	volatile LONG crashed;	// a guarded call faulted: never call or unload it again
	LONG crashReported;
	int lastIn, lastOut;		// 0.9904: sample counts for the debug log
	long sumIn, sumOut;

	struct modlisttype *next;
};

struct dspcachetype {
	char *dllPath;
	char *description;

	struct dspcachetype *next;
};

// 2026: a loaded but not yet initialised plug-in library
struct dsplib {
	HINSTANCE inst;
	int type;					// 1 or 2, 0 = unknown
	winampDSPHeader *h2;
	winampDSPHeader1 *h1;
	char file[MAX_PATH];		// file name only
	char desc[256];				// header description (copy)
	int crashed;				// faulted while querying: never FreeLibrary
};

static struct modlisttype *modlist = NULL;
static struct dspcachetype *dspcache = NULL;

// DLL Functions
winampDSPModule *getModule(int which);

void config(struct winampDSPModule *this_mod);
int init(struct winampDSPModule *this_mod);
void quit(struct winampDSPModule *this_mod);

int modify_samples(struct winampDSPModule *this_mod, short *samples, int numsamples, int bps, int nch, int srate);

// Functions
// 2026: correct window/dialog procedure prototypes (were BOOL APIENTRY (HWND, UINT, UINT, LONG))
LRESULT CALLBACK GetMain(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK GetAdd(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK GetAbout(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

POINT startup(void);
void startup2(void);
void startup3(void);

void closeup(void);

void movenodeup(void);
void movenodedown(void);
void removenode(void);
void confignode(void);
void selectnode(void);
void reloadnode(void);
void loadlist(void);
void savelist(void);

LRESULT CALLBACK CallWndProc(int nCode, WPARAM wParam, LPARAM lParam);

static void report_crashes(void);

// Module header, includes version, description, and address of the module retriever function
winampDSPHeader hdr = {DSP_HDRVER, PROGRAMNAME, getModule};

// the module
winampDSPModule mod =
{
	"MuchFX\xb2 Multi DSP Module",
	NULL,	// hwndParent
	NULL,	// hDllInstance
	config,
	init,
	modify_samples,
	quit,
	NULL
};

// Tables
struct muchbutton {
	int sx;
	int sy;
	int x;
	int y;
	int xr;
	int yr;
	int xp;
	int yp;
};

// sx,sy size; x,y place in the window; xr,yr normal and xp,yp pressed
// image in the skin bitmap.  0.9905: comments corrected to what each
// button does (see WM_LBUTTONUP).
struct muchbutton butTab[9] = {
	{23, 18, 11, 86, 11, 86, 19, 156},		// + (Add)
	{23, 18, 34, 86, 34, 86, 42, 156},		// - (Remove)
	{23, 18, 57, 86, 57, 86, 65, 156},		// CFG
	{23, 18, 80, 86, 80, 86, 88, 156},		// move down
	{23, 18, 103, 86, 103, 86, 111, 156},	// move up
	{23, 18, 208, 86, 208, 86, 134, 156},	// LOAD
	{23, 18, 231, 86, 231, 86, 157, 156},	// SAVE
	{47, 15, 143, 86, 143, 86, 180, 156},	// ABOUT
	{ 9,  9, 264, 3, 264, 3, 1, 156},		// WINSHADE (changed by windowshade())
};


// 2026: DllMain replaces the old _DllMainCRTStartup stub.  Only cheap,
// loader-lock-safe work here.
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpReserved)
{
	if (fdwReason == DLL_PROCESS_ATTACH)
	{
		DWORD n;

		g_hInst = hinstDLL;
		DisableThreadLibraryCalls(hinstDLL);
		InitializeCriticalSection(&chainLock);
		InitializeCriticalSection(&logLock);
		n = GetModuleFileNameA(hinstDLL, g_dllFile, MAX_PATH);
		if (n == 0 || n >= MAX_PATH)
			g_dllFile[0] = '\0';
	}
	else if (fdwReason == DLL_PROCESS_DETACH && lpReserved == NULL)
	{
		// FreeLibrary (not process exit): no other thread can be inside us
		// any more, because the UI thread holds a reference until it exits.
		DeleteCriticalSection(&chainLock);
		DeleteCriticalSection(&logLock);
	}
	return TRUE;
}

// Anuther dec's
// this is the only exported symbol. returns our main header.
// 2026: Winamp 5.5+ calls winampDSPGetHeader2(HWND hwndParent); older hosts
// pass no argument.  The argument is never read (it may be garbage on old
// hosts); cdecl means the caller removes it either way.  Exported
// undecorated through dsp_muchfx.def.
__declspec( dllexport ) winampDSPHeader * __cdecl winampDSPGetHeader2(HWND hwndParent)
{
	(void) hwndParent;
	return &hdr;
}

// getmodule routine from the main header. Returns NULL if an invalid module was requested,
// otherwise returns either mod1 or mod2 depending on 'which'.
winampDSPModule *getModule(int which)
{
	switch (which)
	{
		case 0: return &mod;
		default:return NULL;
	}
}

// ---------------------------------------------------------------------
// 2026: small helpers (bounded strings, diagnostic log, paths)
// ---------------------------------------------------------------------

// snprintf that always terminates (msvcrt's _vsnprintf does not on overflow)
static void sfmt(char *buf, size_t size, const char *fmt, ...) __attribute__((format(ms_printf, 3, 4)));
static void sfmt(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;

	if (!size)
		return;
	va_start(ap, fmt);
	_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	buf[size - 1] = '\0';
}

// strncpy that always terminates
static void scopy(char *dst, const char *src, size_t size)
{
	size_t l;

	if (!size)
		return;
	if (!src)
		src = "";
	l = strlen(src);
	if (l > size - 1)
		l = size - 1;
	memmove(dst, src, l);
	dst[l] = '\0';
}

// appends src to dst (capacity size); returns 0 if it did not fit
static int scat(char *dst, const char *src, size_t size)
{
	size_t l = strlen(dst), s = strlen(src);

	if (l + s + 1 > size)
		return 0;
	memcpy(dst + l, src, s + 1);
	return 1;
}

static int is_dir(const char *p)
{
	DWORD a = GetFileAttributesA(p);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// ---- optional diagnostic log --------------------------------------------
// Enabled when "dsp_muchfx.debug" exists beside the DLL or the environment
// variable MUCHFX_DEBUG is set to anything.  Each line is appended and the
// file closed again, so the last line survives a crash of the host.
static BOOL dbgOn = FALSE;
static char dbgFile[MAX_PATH];

static void dbg(const char *fmt, ...) __attribute__((format(ms_printf, 1, 2)));
static void dbg(const char *fmt, ...)
{
	char line[1200];
	size_t n;
	SYSTEMTIME st;
	va_list ap;
	HANDLE h;
	DWORD w;

	if (!dbgOn || !dbgFile[0])
		return;

	GetLocalTime(&st);
	sfmt(line, sizeof(line) - 2, "%04u-%02u-%02u %02u:%02u:%02u.%03u [tid %5lu] ",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
		st.wMilliseconds, GetCurrentThreadId());
	n = strlen(line);
	va_start(ap, fmt);
	_vsnprintf(line + n, sizeof(line) - 2 - n, fmt, ap);
	va_end(ap);
	line[sizeof(line) - 3] = '\0';
	n = strlen(line);
	line[n++] = '\r';
	line[n++] = '\n';

	EnterCriticalSection(&logLock);
	h = CreateFileA(dbgFile, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h != INVALID_HANDLE_VALUE)
	{
		WriteFile(h, line, (DWORD) n, &w, NULL);
		FlushFileBuffers(h);
		CloseHandle(h);
	}
	LeaveCriticalSection(&logLock);
}

static void dbg_setup(void)
{
	char flag[MAX_PATH + 32];
	char env[8];

	sfmt(flag, sizeof(flag), "%s\\dsp_muchfx.debug", plugindir);
	dbgOn = (GetFileAttributesA(flag) != INVALID_FILE_ATTRIBUTES) ||
		(GetEnvironmentVariableA("MUCHFX_DEBUG", env, sizeof(env)) > 0);
	if (!dbgOn)
		return;

	if (lstrcmpiA(inidir, plugindir) != 0 && strlen(inidir) + 16 < MAX_PATH)
		sfmt(dbgFile, sizeof(dbgFile), "%s\\dsp_muchfx.log", inidir);
	else
	{
		char tmp[MAX_PATH];
		DWORD n = GetTempPathA(sizeof(tmp), tmp);

		if (n == 0 || n + 16 >= sizeof(tmp))
			scopy(tmp, "C:\\", sizeof(tmp));
		sfmt(dbgFile, sizeof(dbgFile), "%sdsp_muchfx.log", tmp);
	}
}

// Gets the directory out of a full path
void extractpathname(char *plugindir)
{
	char *filenamep = plugindir;

	do {
		if (*plugindir == '\\')
			filenamep = plugindir;
	} while (*plugindir++ != '\0');

	*filenamep = '\0';
}

// 2026: Winamp's main window, given to hosted modules as hwndParent.
static HWND find_winamp(HWND given)
{
	HWND h;
	DWORD pid = 0;

	if (given && IsWindow(given))
		return given;

	h = FindWindowA("Winamp v1.x", NULL);
	if (h)
		GetWindowThreadProcessId(h, &pid);
	return (pid == GetCurrentProcessId()) ? h : NULL;
}

// 2026: WM_WA_IPC that cannot hang forever when called from another thread
static LRESULT wa_ipc(WPARAM wParam, LPARAM ipc)
{
	DWORD_PTR res = 0;

	if (!hwndWinamp)
		return 0;
	if (GetWindowThreadProcessId(hwndWinamp, NULL) == GetCurrentThreadId())
		return SendMessageA(hwndWinamp, WM_WA_IPC, wParam, ipc);
	if (!SendMessageTimeoutA(hwndWinamp, WM_WA_IPC, wParam, ipc,
			SMTO_NORMAL | SMTO_ABORTIFHUNG, 5000, &res))
		return 0;
	return (LRESULT) res;
}

// 2026: settings go to Winamp's settings directory (writable for a normal
// user), not into the Plugins folder under Program Files.
static void setup_paths(void)
{
	const char *p;
	char sub[MAX_PATH];

	scopy(plugindir, g_dllFile, sizeof(plugindir));
	extractpathname(plugindir);
	scopy(inidir, plugindir, sizeof(inidir));

	p = (const char *) wa_ipc(0, IPC_GETINIDIRECTORY);
	if (mfx_str_ok(p) && strlen(p) + 32 < MAX_PATH && is_dir(p))
		scopy(inidir, p, sizeof(inidir));
	else
	{
		// Unicode-only hosts: accept the wide path if it converts losslessly
		const WCHAR *w = (const WCHAR *) wa_ipc(0, IPC_GETINIDIRECTORYW);
		char a[MAX_PATH];
		BOOL lossy = FALSE;

		if ((UINT_PTR) w >= 0x10000 && !IsBadStringPtrW(w, MAX_PATH) &&
			WideCharToMultiByte(CP_ACP, 0, w, -1, a, sizeof(a), NULL, &lossy) > 0 &&
			!lossy && strlen(a) + 32 < MAX_PATH && is_dir(a))
			scopy(inidir, a, sizeof(inidir));
	}
	if (inidir[0] && inidir[strlen(inidir) - 1] == '\\')
		inidir[strlen(inidir) - 1] = '\0';

	sfmt(legacy_ini, sizeof(legacy_ini), "%s\\plugin.ini", plugindir);

	if (lstrcmpiA(inidir, plugindir) != 0)
	{
		sfmt(sub, sizeof(sub), "%s\\Plugins", inidir);
		CreateDirectoryA(sub, NULL);
		if (!is_dir(sub))
			scopy(sub, inidir, sizeof(sub));
	}
	else
		scopy(sub, plugindir, sizeof(sub));

	scopy(setdir, sub, sizeof(setdir));		// 0.9905
	sfmt(plugin_ini, sizeof(plugin_ini), "%s\\plugin.ini", sub);
	sfmt(cache_pic, sizeof(cache_pic), "%s\\dsp_mfx2.pic", sub);
}

// 2026: reads [MuchFX] key from the new settings file, falling back to the
// old <Plugins>\plugin.ini so existing settings are kept.
static void ini_get(const char *key, char *buf, DWORD size)
{
	GetPrivateProfileStringA("MuchFX", key, "\x01", buf, size, plugin_ini);
	if (strcmp(buf, "\x01") == 0)
		GetPrivateProfileStringA("MuchFX", key, "", buf, size, legacy_ini);
}

static void ini_put(const char *key, const char *val)
{
	if (!WritePrivateProfileStringA("MuchFX", key, val, plugin_ini))
		dbg("cannot write %s to %s (error %lu)", key, plugin_ini, GetLastError());
}

// ---------------------------------------------------------------------
// 0.9905: skins
// ---------------------------------------------------------------------

// The skin bitmap is only ever selected into short-lived memory DCs made
// by skin_dc() and released by skin_dc_done() in the same function, all on
// the UI thread; so whenever load_skin()/free_skin() run (UI thread, or
// init()/quit() while no UI thread exists) it is selected nowhere.
static HDC skin_dc(HDC ref, HGDIOBJ *old)
{
	HDC dc = CreateCompatibleDC(ref);

	*old = NULL;
	if (dc)
		*old = SelectObject(dc, hbmpSource);
	return dc;
}

static void skin_dc_done(HDC dc, HGDIOBJ old)
{
	if (!dc)
		return;
	if (old)
		SelectObject(dc, old);		// deselect the skin bitmap
	DeleteDC(dc);
}

static void free_skin(void)
{
	if (hbmpSource)
		DeleteObject(hbmpSource);
	if (hBrush1)
		DeleteObject(hBrush1);
	if (hBrush2)
		DeleteObject(hBrush2);
	hbmpSource = NULL;
	hBrush1 = hBrush2 = NULL;
}

static const struct skindef *skin_def(int idx)
{
	return (idx == SKIN_CUSTOM) ? &customDef : &skinTab[idx];
}

// Folder holding dsp_muchfx_skin.bmp: the settings folder (where plugin.ini
// is) wins over the folder of this DLL.  FALSE if neither has the file.
static BOOL custom_skin_dir(char *dir, size_t size)
{
	const char *cand[2];
	int i;

	cand[0] = setdir;
	cand[1] = plugindir;
	for (i = 0; i < 2; i++)
	{
		char path[MAX_PATH + 32];
		DWORD a;

		if (!cand[i][0])
			continue;
		sfmt(path, sizeof(path), "%s\\%s", cand[i], CUSTOM_BMP);
		a = GetFileAttributesA(path);
		if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY))
		{
			scopy(dir, cand[i], size);
			return TRUE;
		}
	}
	return FALSE;
}

// Checks the file header of a custom skin: a Windows BMP of exactly
// SKIN_W x SKIN_H, uncompressed, 8, 24 or 32 bits per pixel.
static BOOL custom_bmp_ok(const char *path)
{
	BITMAPFILEHEADER fh;
	BITMAPINFOHEADER ih;
	DWORD got = 0;
	BOOL read = FALSE, ok = FALSE;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

	if (h == INVALID_HANDLE_VALUE)
	{
		dbg("custom skin %s: cannot open (error %lu)", path, GetLastError());
		return FALSE;
	}
	memset(&fh, 0, sizeof(fh));
	memset(&ih, 0, sizeof(ih));
	if (ReadFile(h, &fh, sizeof(fh), &got, NULL) && got == sizeof(fh) &&
		ReadFile(h, &ih, sizeof(ih), &got, NULL) && got == sizeof(ih))
		read = TRUE;
	CloseHandle(h);

	if (read)
		ok = fh.bfType == 0x4D42 && ih.biSize >= sizeof(BITMAPINFOHEADER) &&
			ih.biWidth == SKIN_W && (ih.biHeight == SKIN_H || ih.biHeight == -SKIN_H) &&
			ih.biPlanes == 1 &&
			((ih.biCompression == BI_RGB &&
				(ih.biBitCount == 8 || ih.biBitCount == 24 || ih.biBitCount == 32)) ||
			 (ih.biCompression == BI_BITFIELDS && ih.biBitCount == 32));
	if (!ok)
		dbg("custom skin %s ignored: needs an uncompressed %dx%d BMP with 8, 24 or "
			"32 bits per pixel (file: %s%ldx%ld, %u bpp, compression %lu)", path,
			SKIN_W, SKIN_H, (read && fh.bfType == 0x4D42) ? "" : "not a BMP, ",
			(long) ih.biWidth, (long) ih.biHeight, (unsigned) ih.biBitCount,
			(unsigned long) ih.biCompression);
	return ok;
}

// "r,g,b" from the custom skin's .ini, else def
static COLORREF ini_colour(const char *file, const char *key, COLORREF def)
{
	char buf[64];
	int r, g, b;

	GetPrivateProfileStringA("skin", key, "", buf, sizeof(buf), file);
	if (sscanf(buf, "%d , %d , %d", &r, &g, &b) == 3 &&
		r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255)
		return RGB(r, g, b);
	return def;
}

// Loads dsp_muchfx_skin.bmp (validated) and its colours into *bmp / *def.
static BOOL load_custom(HBITMAP *bmp, struct skindef *def)
{
	char dir[MAX_PATH], path[MAX_PATH + 32], ini[MAX_PATH + 32];
	BITMAP bm;

	*bmp = NULL;
	*def = customDefaults;
	if (!custom_skin_dir(dir, sizeof(dir)))
	{
		dbg("custom skin: no %s in %s or %s", CUSTOM_BMP, setdir, plugindir);
		return FALSE;
	}
	sfmt(path, sizeof(path), "%s\\%s", dir, CUSTOM_BMP);
	sfmt(ini, sizeof(ini), "%s\\%s", dir, CUSTOM_INI);
	if (!custom_bmp_ok(path))
		return FALSE;

	*bmp = (HBITMAP) LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
	if (*bmp && (!GetObjectA(*bmp, sizeof(bm), &bm) ||
		bm.bmWidth != SKIN_W || bm.bmHeight != SKIN_H))
	{
		DeleteObject(*bmp);
		*bmp = NULL;
	}
	if (!*bmp)
	{
		dbg("custom skin %s: LoadImage failed (error %lu)", path, GetLastError());
		return FALSE;
	}

	// optional colours; a missing file or key keeps the default
	def->fillList = GetPrivateProfileIntA("skin", "fill_list", def->fillList, ini) != 0;
	def->listBg = ini_colour(ini, "list_bg", def->listBg);
	def->selBg = ini_colour(ini, "selected_bg", def->selBg);
	def->text = ini_colour(ini, "text", def->text);
	def->textSel = ini_colour(ini, "selected_text", def->textSel);
	def->textOff = ini_colour(ini, "unticked_text", def->textOff);
	def->textBad = ini_colour(ini, "crashed_text", def->textBad);
	dbg("custom skin: %s (colours from %s)", path, ini);
	return TRUE;
}

// Loads skin 'idx' (bitmap and the two list brushes).  The new objects are
// created first; the old ones are deleted only when all three exist, so a
// failure leaves the current skin in place.
static BOOL load_skin(int idx)
{
	HBITMAP bmp = NULL;
	HBRUSH b1, b2;
	struct skindef cdef;
	const struct skindef *d;

	if (idx < 0 || idx >= SKIN_COUNT)
		idx = SKIN_CLASSIC;

	if (idx == SKIN_CUSTOM)
	{
		if (!load_custom(&bmp, &cdef))
			return FALSE;
		d = &cdef;
	}
	else
	{
		d = &skinTab[idx];
		bmp = LoadBitmap(g_hInst, MAKEINTRESOURCE(d->bitmap));
	}
	b1 = CreateSolidBrush(d->listBg);
	b2 = CreateSolidBrush(d->selBg);
	if (!bmp || !b1 || !b2)
	{
		dbg("skin %s: cannot load (bitmap %p)", d->key, (void *) bmp);
		if (bmp)
			DeleteObject(bmp);
		if (b1)
			DeleteObject(b1);
		if (b2)
			DeleteObject(b2);
		return FALSE;
	}

	free_skin();
	hbmpSource = bmp;
	hBrush1 = b1;
	hBrush2 = b2;
	if (idx == SKIN_CUSTOM)
		customDef = cdef;
	skinCur = idx;
	return TRUE;
}

// skin named in plugin.ini ("skin" = classic | fusion | modern | custom),
// else classic
static int skin_from_ini(void)
{
	char name[32];
	int i;

	ini_get("skin", name, sizeof(name));
	for (i = 0; i < SKIN_BUILTIN; i++)
		if (!lstrcmpiA(name, skinTab[i].key))
			return i;
	if (!lstrcmpiA(name, customDefaults.key))
		return SKIN_CUSTOM;
	return SKIN_CLASSIC;
}

// Skin menu choice: load, repaint and remember.  Choosing "custom" again
// reloads the file.  UI thread only.
static void set_skin(HWND hwnd, int idx)
{
	if (idx < 0 || idx >= SKIN_COUNT || (idx == skinCur && idx != SKIN_CUSTOM))
		return;
	if (!load_skin(idx))
	{
		MessageBeep(MB_ICONEXCLAMATION);
		return;
	}
	dbg("skin: %s", skin_def(idx)->key);
	ini_put("skin", skin_def(idx)->key);
	RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
}

// Right-click menu of the stacker window: Skin > Classic / Fusion / Modern
// [/ Custom, only when dsp_muchfx_skin.bmp exists or is in use].
// pt in screen coordinates.  UI thread only.
static void skin_menu(HWND hwnd, POINT pt)
{
	HMENU menu = CreatePopupMenu();
	HMENU sub = CreatePopupMenu();
	char dir[MAX_PATH];
	int i, n, cmd;

	if (!menu || !sub)
	{
		if (sub)
			DestroyMenu(sub);
		if (menu)
			DestroyMenu(menu);
		return;
	}
	n = SKIN_BUILTIN;
	if (skinCur == SKIN_CUSTOM || custom_skin_dir(dir, sizeof(dir)))
		n = SKIN_COUNT;		// custom is the last entry
	for (i = 0; i < n; i++)
		AppendMenuA(sub, MF_STRING, IDM_SKIN_FIRST + i,
			(i == SKIN_CUSTOM) ? customDefaults.menu : skinTab[i].menu);
	if (skinCur < n)
		CheckMenuRadioItem(sub, IDM_SKIN_FIRST, IDM_SKIN_FIRST + n - 1,
			IDM_SKIN_FIRST + skinCur, MF_BYCOMMAND);
	if (!AppendMenuA(menu, MF_POPUP, (UINT_PTR) sub, "&Skin"))
	{
		DestroyMenu(sub);
		DestroyMenu(menu);
		return;
	}

	// the usual dance so the menu closes when the user clicks elsewhere
	SetForegroundWindow(hwnd);
	cmd = (int) TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
		pt.x, pt.y, 0, hwnd, NULL);
	PostMessageA(hwnd, WM_NULL, 0, 0);
	DestroyMenu(menu);		// destroys the sub-menu too

	if (cmd >= IDM_SKIN_FIRST && cmd < IDM_SKIN_FIRST + n)
		set_skin(hwnd, cmd - IDM_SKIN_FIRST);
}

// 2026: waits for a handle while still answering messages SENT to this
// thread (hosted plug-ins often SendMessage() to Winamp's main window during
// Init/Quit; a plain WaitForSingleObject there can deadlock).
static DWORD wait_pumping(HANDLE h, DWORD ms)
{
	DWORD start = GetTickCount();

	for (;;)
	{
		DWORD spent = GetTickCount() - start;
		DWORD r;
		MSG m;

		if (spent >= ms)
			return WAIT_TIMEOUT;
		r = MsgWaitForMultipleObjects(1, &h, FALSE, ms - spent, QS_SENDMESSAGE);
		if (r != WAIT_OBJECT_0 + 1)
			return r;
		PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
	}
}

// 2026: takes chainLock from the UI thread without deadlocking against a
// hosted plug-in that SendMessage()s to one of our windows from inside
// ModifySamples (which runs with chainLock held).
static void chain_lock_ui(void)
{
	while (!TryEnterCriticalSection(&chainLock))
	{
		MSG m;

		PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
		Sleep(1);
	}
}

static void chain_unlock(void)
{
	LeaveCriticalSection(&chainLock);
}

static void node_set_ready(struct modlisttype *n, LONG ready)
{
	chain_lock_ui();
	n->ready = ready;
	chain_unlock();
}

// ---------------------------------------------------------------------
// 2026: guarded calls into hosted plug-ins
// ---------------------------------------------------------------------

enum {
	HC_HDR2, HC_HDR1, HC_GETMOD2, HC_GETMOD1,
	HC_INIT2, HC_INIT1, HC_RESTART1, HC_CONFIG2, HC_CONFIG1,
	HC_QUIT2, HC_QUIT1, HC_MODIFY2, HC_MODIFY1, HC_LOADLIB
};

struct hcall {
	int op;
	void *fn;			// function to call (unused for HC_LOADLIB)
	void *p;			// module pointer / file name
	HWND hwnd;
	int i;
	short *samples;
	int numsamples, bps, nch, srate;
	INT_PTR ret;
};

typedef winampDSPModule  *(*getmod2_t)(int);
typedef winampDSPModule1 *(*getmod1_t)(int);
typedef int  (*init2_t)(winampDSPModule *);
typedef int  (*init1_t)(winampDSPModule1 *);
typedef void (*void2_t)(winampDSPModule *);
typedef void (*void1_t)(winampDSPModule1 *);
typedef int  (*modify2_t)(winampDSPModule *, short *, int, int, int, int);
typedef void (*modify1_t)(winampDSPModule1 *, short *);

static void __cdecl hcall_thunk(void *v)
{
	struct hcall *c = (struct hcall *) v;

	switch (c->op) {
	case HC_HDR2:		c->ret = (INT_PTR) ((winampDSPGetHeaderType) c->fn)(c->hwnd); break;
	case HC_HDR1:		c->ret = (INT_PTR) ((winampDSPGetHeaderType1) c->fn)(); break;
	case HC_GETMOD2:	c->ret = (INT_PTR) ((getmod2_t) c->fn)(c->i); break;
	case HC_GETMOD1:	c->ret = (INT_PTR) ((getmod1_t) c->fn)(c->i); break;
	case HC_INIT2:		c->ret = ((init2_t) c->fn)((winampDSPModule *) c->p); break;
	case HC_INIT1:
	case HC_RESTART1:	c->ret = ((init1_t) c->fn)((winampDSPModule1 *) c->p); break;
	case HC_CONFIG2:
	case HC_QUIT2:		((void2_t) c->fn)((winampDSPModule *) c->p); break;
	case HC_CONFIG1:
	case HC_QUIT1:		((void1_t) c->fn)((winampDSPModule1 *) c->p); break;
	case HC_MODIFY2:	c->ret = ((modify2_t) c->fn)((winampDSPModule *) c->p,
							c->samples, c->numsamples, c->bps, c->nch, c->srate); break;
	case HC_MODIFY1:	((modify1_t) c->fn)((winampDSPModule1 *) c->p, c->samples); break;
	case HC_LOADLIB:	c->ret = (INT_PTR) LoadLibraryA((const char *) c->p); break;
	}
}

static const char *hc_name[] = {
	"winampDSPGetHeader2", "winampDSPGetHeader", "getModule", "getModule",
	"Init", "Init", "Restart", "Config", "Config",
	"Quit", "Quit", "ModifySamples", "ModifySamples", "LoadLibrary"
};

// 0.9904: x87/MMX/SSE state around every call into a plug-in.  A plug-in
// that leaves MMX state without EMMS (x87 tags in use) or changes the FPU
// control word / MXCSR (rounding, precision, flush-to-zero) would make the
// floating-point code of the NEXT module (or of Winamp) produce garbage.
// The calling convention requires an empty x87 stack on return from an
// int/void function, so emptying it and restoring the control words is
// always safe.
static int fpu_guarded_call(struct hcall *c, DWORD *code)
{
	static int haveMmx = -1, haveSse = -1;
	unsigned short cw = 0, cw2 = 0;
	unsigned int csr = 0, csr2 = 0;
	unsigned short env[14];
	int ok;

	if (haveMmx < 0)
	{
		haveMmx = IsProcessorFeaturePresent(PF_MMX_INSTRUCTIONS_AVAILABLE) ? 1 : 0;
		haveSse = IsProcessorFeaturePresent(PF_XMMI_INSTRUCTIONS_AVAILABLE) ? 1 : 0;
	}
	__asm__ __volatile__ ("fnstcw %0" : "=m" (cw));
	if (haveSse)
		__asm__ __volatile__ ("stmxcsr %0" : "=m" (csr));

	ok = mfx_guarded_call(hcall_thunk, c, code);

	// fnstenv also masks all x87 exceptions, so the control word is
	// reloaded below in every case
	__asm__ __volatile__ ("fnstenv %0" : "=m" (env));	// env[4] = tag word
	cw2 = env[0];
	if (haveSse)
		__asm__ __volatile__ ("stmxcsr %0" : "=m" (csr2));
	if (env[4] != 0xFFFF)
	{
		if (haveMmx)
			__asm__ __volatile__ ("emms");
		else
			__asm__ __volatile__ ("fninit");
	}
	__asm__ __volatile__ ("fnclex");
	__asm__ __volatile__ ("fldcw %0" : : "m" (cw));
	if (haveSse)
		__asm__ __volatile__ ("ldmxcsr %0" : : "m" (csr));

	if (dbgOn && (env[4] != 0xFFFF || cw2 != cw || csr2 != csr))
	{
		static volatile LONG reports;

		if (InterlockedIncrement(&reports) <= 20)
			dbg("%s %s left FPU state changed (tags %04X, cw %04X->%04X, mxcsr %08X->%08X) - restored",
				c->op == HC_LOADLIB ? "" : "plug-in", hc_name[c->op], env[4], cw, cw2, csr, csr2);
	}
	return ok;
}

// Returns 1 = returned normally, 0 = exception caught (plug-in is now
// "crashed"), -1 = not called because the code pointer is invalid.
static int hcall_run(struct hcall *c, const char *file)
{
	DWORD code = 0;

	c->ret = 0;
	if (c->op != HC_LOADLIB && !mfx_code_ok(c->fn))
	{
		dbg("%s: %s pointer %p is not executable code - not called",
			file, hc_name[c->op], c->fn);
		return -1;
	}
	if (fpu_guarded_call(c, &code))
		return 1;
	dbg("%s: EXCEPTION 0x%08lX inside %s - plug-in disabled",
		file, code, hc_name[c->op]);
	return 0;
}

// ---------------------------------------------------------------------
// 2026: loading hosted plug-ins (one place instead of four copies)
// ---------------------------------------------------------------------

// Other stackers are never loaded inside this one (recursion), nor is this DLL.
static int is_excluded(const char *file)
{
	static const char *const stackers[] = {
		"dsp_mfx2.dll", "dsp_muchfx.dll", "dsp_multiple.dll", "dsp_stacker.dll", NULL
	};
	char full[MAX_PATH + 1];
	char l1[MAX_PATH], l2[MAX_PATH];
	int i;

	for (i = 0; stackers[i]; i++)
		if (!lstrcmpiA(file, stackers[i]))
			return 1;
	if (!_strnicmp(file, "dsp_muchfx", 10) || !_strnicmp(file, "dsp_mfx", 7))
		return 1;

	sfmt(full, sizeof(full), "%s\\%s", plugindir, file);
	if (!lstrcmpiA(full, g_dllFile))
		return 1;
	if (GetLongPathNameA(full, l1, sizeof(l1)) && GetLongPathNameA(g_dllFile, l2, sizeof(l2)) &&
		!lstrcmpiA(l1, l2))
		return 1;
	return 0;
}

// File names go into a space/comma separated list in plugin.ini.
static int valid_file_name(const char *file)
{
	size_t l = strlen(file);

	if (l == 0 || l + strlen(plugindir) + 2 >= MAX_PATH)
		return 0;
	return strpbrk(file, "\\/:, \t") == NULL;
}

static void lib_close(struct dsplib *L)
{
	if (L->inst)
	{
		if (L->crashed)
			dbg("%s: kept loaded (it crashed, unloading could crash the player)", L->file);
		else
			FreeLibrary(L->inst);
	}
	L->inst = NULL;
	L->h1 = NULL;
	L->h2 = NULL;
	L->type = 0;
}

// Loads <plugindir>\file and reads its header with Winamp's HWND.
// Returns 1 on success; on failure fills err and leaves L closed.
static int lib_open(struct dsplib *L, const char *file, char *err, size_t errsize)
{
	char full[MAX_PATH + 1];
	struct hcall c;
	FARPROC p2, p1;
	int r;

	memset(L, 0, sizeof(*L));
	scopy(L->file, file, sizeof(L->file));

	if (!valid_file_name(file))
	{
		sfmt(err, errsize, "invalid file name");
		return 0;
	}
	if (is_excluded(file))
	{
		sfmt(err, errsize, "this is a DSP stacker itself; not loaded to avoid recursion");
		return 0;
	}

	sfmt(full, sizeof(full), "%s\\%s", plugindir, file);
	memset(&c, 0, sizeof(c));
	c.op = HC_LOADLIB;
	c.p = full;
	dbg("loading %s", full);
	r = hcall_run(&c, file);
	L->inst = (HINSTANCE) c.ret;
	if (r == 0)
	{
		L->crashed = 1;
		sfmt(err, errsize, "crashed while loading (DllMain)");
		return 0;
	}
	if (!L->inst)
	{
		sfmt(err, errsize, "LoadLibrary failed (error %lu)", GetLastError());
		dbg("%s: %s", file, err);
		return 0;
	}
	dbg("%s: loaded at %p", file, (void *) L->inst);

	p2 = GetProcAddress(L->inst, "winampDSPGetHeader2");
	p1 = GetProcAddress(L->inst, "winampDSPGetHeader");

	memset(&c, 0, sizeof(c));
	if (p2)
	{
		// Winamp 5.5+ passes its main window here; dsp_sps.dll and other
		// modern plug-ins use it at once to query Winamp's service API.
		c.op = HC_HDR2;
		c.fn = (void *) p2;
		c.hwnd = hwndWinamp;
	}
	else if (p1)
	{
		c.op = HC_HDR1;
		c.fn = (void *) p1;
	}
	else
	{
		sfmt(err, errsize, "not a Winamp DSP plug-in (no winampDSPGetHeader2 export)");
		lib_close(L);
		return 0;
	}

	r = hcall_run(&c, file);
	if (r == 0)
	{
		L->crashed = 1;
		sfmt(err, errsize, "crashed in %s", hc_name[c.op]);
		lib_close(L);
		return 0;
	}
	if (r < 0)
	{
		sfmt(err, errsize, "invalid %s export", hc_name[c.op]);
		lib_close(L);
		return 0;
	}

	if (c.op == HC_HDR2)
	{
		winampDSPHeader *h = (winampDSPHeader *) c.ret;

		if (!mfx_ptr_ok(h, sizeof(*h)))
		{
			sfmt(err, errsize, "returned no header (%p)", (void *) h);
			lib_close(L);
			return 0;
		}
		dbg("%s: v2 header %p, version 0x%X", file, (void *) h, h->version);
		// 0x20 is the only published layout; later SDKs only append fields,
		// and we read/write nothing past getModule.
		if (h->version < DSP_HDRVER || h->version > 0xFF)
		{
			sfmt(err, errsize, "unknown header version 0x%X", h->version);
			lib_close(L);
			return 0;
		}
		if (!mfx_code_ok((void *) h->getModule) || !mfx_str_ok(h->description))
		{
			sfmt(err, errsize, "header contains invalid pointers");
			lib_close(L);
			return 0;
		}
		L->type = 2;
		L->h2 = h;
		scopy(L->desc, h->description, sizeof(L->desc));
	}
	else
	{
		winampDSPHeader1 *h = (winampDSPHeader1 *) c.ret;

		if (!mfx_ptr_ok(h, sizeof(*h)))
		{
			sfmt(err, errsize, "returned no header (%p)", (void *) h);
			lib_close(L);
			return 0;
		}
		dbg("%s: v1 header %p, version 0x%X", file, (void *) h, h->version);
		if (h->version != DSP_HDRVER_1)
		{
			sfmt(err, errsize, "unknown header version 0x%X", h->version);
			lib_close(L);
			return 0;
		}
		if (!mfx_code_ok((void *) h->getModule) || !mfx_str_ok(h->description))
		{
			sfmt(err, errsize, "header contains invalid pointers");
			lib_close(L);
			return 0;
		}
		L->type = 1;
		L->h1 = h;
		scopy(L->desc, h->description, sizeof(L->desc));
	}

	if (!_strnicmp(L->desc, "muchfx", 6))
	{
		sfmt(err, errsize, "this is a MuchFX stacker; not loaded to avoid recursion");
		lib_close(L);
		return 0;
	}
	dbg("%s: description \"%s\"", file, L->desc);
	return 1;
}

// Returns module 'index' of an open library (validated), or NULL at the end
// of the list / on error.  L->crashed is set if getModule faulted.
static void *lib_module(struct dsplib *L, int index, char *desc, size_t descsize)
{
	struct hcall c;
	int r;

	if (!L->inst || index < 0 || index >= MAX_MODULES_PER_LIB)
		return NULL;

	memset(&c, 0, sizeof(c));
	c.op = (L->type == 2) ? HC_GETMOD2 : HC_GETMOD1;
	c.fn = (L->type == 2) ? (void *) L->h2->getModule : (void *) L->h1->getModule;
	c.i = index;
	r = hcall_run(&c, L->file);
	if (r == 0)
		L->crashed = 1;
	if (r <= 0 || !c.ret)
		return NULL;

	if (L->type == 2)
	{
		winampDSPModule *m = (winampDSPModule *) c.ret;

		if (!mfx_ptr_ok(m, sizeof(*m)) || !mfx_str_ok(m->description) ||
			!mfx_code_ok((void *) m->Init) || !mfx_code_ok((void *) m->ModifySamples) ||
			!mfx_code_ok((void *) m->Quit))
		{
			dbg("%s: module %d (%p) has invalid pointers", L->file, index, (void *) m);
			return NULL;
		}
		if (desc)
			scopy(desc, m->description, descsize);
		dbg("%s: module %d = %p \"%s\"", L->file, index, (void *) m, m->description);
		return m;
	}
	else
	{
		winampDSPModule1 *m = (winampDSPModule1 *) c.ret;

		if (!mfx_ptr_ok(m, sizeof(*m)) || !mfx_str_ok(m->description) ||
			!mfx_code_ok((void *) m->Init) || !mfx_code_ok((void *) m->ModifySamples) ||
			!mfx_code_ok((void *) m->Quit) || !mfx_code_ok((void *) m->Restart))
		{
			dbg("%s: module %d (%p) has invalid pointers", L->file, index, (void *) m);
			return NULL;
		}
		if (desc)
			scopy(desc, m->description, descsize);
		dbg("%s: module %d = %p \"%s\" (v1)", L->file, index, (void *) m, m->description);
		return m;
	}
}

// Fills in the fields the host is responsible for.  hwndParent is Winamp's
// main window (2026: was the stacker's own window, which cannot answer the
// WM_WA_IPC queries modern plug-ins send to it).
static void module_prepare(int type, void *m, HINSTANCE inst)
{
	if (type == 2)
	{
		((winampDSPModule *) m)->hwndParent = hwndWinamp;
		((winampDSPModule *) m)->hDllInstance = inst;
	}
	else
	{
		winampDSPModule1 *m1 = (winampDSPModule1 *) m;

		m1->hwndParent = hwndWinamp;
		m1->hDllInstance = inst;
		m1->sRate = 44100;
		m1->nCh = 2;
		m1->blockSize = 576;
	}
}

#define NC_OK		0
#define NC_DUP		1	// same as the old addnode() return codes
#define NC_INIT		2
#define NC_NOMEM	3

// Creates a node for module 'index' of L and calls its Init.  On success
// the node owns L->inst (L->inst becomes NULL); the node is not linked yet.
static struct modlisttype *node_create(struct dsplib *L, int index, BOOL enabled,
	char *err, size_t errsize, int *why)
{
	struct modlisttype *temp, *n;
	struct hcall c;
	char desc[256];
	void *m;
	int r;

	*why = NC_INIT;
	m = lib_module(L, index, desc, sizeof(desc));
	if (!m)
	{
		sfmt(err, errsize, L->crashed ? "crashed in getModule(%d)" :
			"module %d not found or invalid", index);
		return NULL;
	}

	// two instances of the same module would share one struct: refuse
	for (temp = modlist; temp; temp = temp->next)
		if (!lstrcmpiA(temp->dllPath, L->file) &&
			(temp->dllModule == index || !strcmp(temp->description, desc)))
		{
			*why = NC_DUP;
			sfmt(err, errsize, "already loaded");
			return NULL;
		}

	n = (struct modlisttype *) calloc(1, sizeof(struct modlisttype));
	if (n)
		n->dllPath = _strdup(L->file);
	if (!n || !n->dllPath)
	{
		free(n);
		*why = NC_NOMEM;
		sfmt(err, errsize, "not enough memory");
		return NULL;
	}

	module_prepare(L->type, m, L->inst);

	memset(&c, 0, sizeof(c));
	c.op = (L->type == 2) ? HC_INIT2 : HC_INIT1;
	c.fn = (L->type == 2) ? (void *) ((winampDSPModule *) m)->Init : (void *) ((winampDSPModule1 *) m)->Init;
	c.p = m;
	r = hcall_run(&c, L->file);
	dbg("%s: Init(module %d) -> %s %d", L->file, index,
		r > 0 ? "returned" : "FAILED", (int) c.ret);
	if (r > 0 && c.ret == 0 && L->type == 1)
	{
		c.op = HC_RESTART1;
		c.fn = (void *) ((winampDSPModule1 *) m)->Restart;
		r = hcall_run(&c, L->file);
		if (r > 0 && c.ret != 0)
		{
			// Init succeeded, so this module does get its Quit
			struct hcall q;

			memset(&q, 0, sizeof(q));
			q.op = HC_QUIT1;
			q.fn = (void *) ((winampDSPModule1 *) m)->Quit;
			q.p = m;
			if (hcall_run(&q, L->file) == 0)
				L->crashed = 1;
		}
	}
	if (r <= 0 || c.ret != 0)
	{
		if (r == 0)
		{
			L->crashed = 1;
			sfmt(err, errsize, "crashed in Init");
		}
		else
			sfmt(err, errsize, "Init failed (returned %d)", (int) c.ret);
		// 2026: Quit is NOT called for a module whose Init failed.
		free(n->dllPath);
		free(n);
		return NULL;
	}

	n->dllType = L->type;
	n->dllModule = index;
	n->dllModuleEn = enabled ? TRUE : FALSE;
	n->dllInst = L->inst;
	if (L->type == 2)
		n->module.v2 = (winampDSPModule *) m;
	else
		n->module.v1 = (winampDSPModule1 *) m;
	scopy(n->description, desc, sizeof(n->description));
	n->ready = 1;
	n->next = NULL;

	L->inst = NULL;		// owned by the node now
	*why = NC_OK;
	return n;
}

// Links a fully built node at the end of the chain.
static void node_append(struct modlisttype *n)
{
	struct modlisttype **pp;

	chain_lock_ui();
	for (pp = &modlist; *pp; pp = &(*pp)->next)
		;
	*pp = n;
	chain_unlock();

	scrollcount++;
	scrollindex = scrollcount - 1;
	if (scrollcount > 4)
		scrollstart = scrollcount - 4;

	dbg("added %s module %d (\"%s\"), %d in chain", n->dllPath, n->dllModule,
		n->description, scrollcount);
	if (mainDialog)
		InvalidateRect(mainDialog, NULL, FALSE);
}

// node at list position 'index' or NULL
static struct modlisttype *node_at(int index)
{
	struct modlisttype *temp = modlist;

	if (index < 0)
		return NULL;
	while (temp && index--)
		temp = temp->next;
	return temp;
}

// ---- unloading only when nothing of the DLL is still in use -------------

struct wndscan {
	HINSTANCE inst;
	DWORD tid;			// our UI thread
	int foreign;		// windows of the DLL owned by other threads
	int destroyed;
};

static int addr_in(const void *a, HINSTANCE inst)
{
	MEMORY_BASIC_INFORMATION mbi;

	if (!a || !VirtualQuery(a, &mbi, sizeof(mbi)))
		return 0;
	return mbi.AllocationBase == (void *) inst;
}

static void scan_one(HWND h, struct wndscan *s)
{
	LONG_PTR wp = IsWindowUnicode(h) ? GetWindowLongPtrW(h, GWLP_WNDPROC)
		: GetWindowLongPtrA(h, GWLP_WNDPROC);
	DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid);

	if (pid != GetCurrentProcessId())
		return;
	if (addr_in((void *) wp, s->inst) ||
		(HINSTANCE) GetClassLongPtrA(h, GCLP_HMODULE) == s->inst)
	{
		if (tid == s->tid && DestroyWindow(h))
			s->destroyed++;
		else
			s->foreign++;
	}
}

static BOOL CALLBACK scan_child(HWND h, LPARAM lp)
{
	scan_one(h, (struct wndscan *) lp);
	return TRUE;
}

static BOOL CALLBACK scan_top(HWND h, LPARAM lp)
{
	DWORD pid = 0;

	GetWindowThreadProcessId(h, &pid);
	if (pid == GetCurrentProcessId())
	{
		EnumChildWindows(h, scan_child, lp);
		scan_one(h, (struct wndscan *) lp);
	}
	return TRUE;
}

// After Quit: destroys windows the plug-in left on our thread, then unloads
// it unless a window procedure of it is still installed elsewhere (for
// example a subclass of Winamp's main window).  A DLL that is still in use
// is deliberately left loaded: a leak is better than a crash.
static void safe_free(HINSTANCE inst, const char *file)
{
	struct wndscan s;
	HWND h = NULL;

	if (!inst)
		return;
	memset(&s, 0, sizeof(s));
	s.inst = inst;
	s.tid = GetCurrentThreadId();
	EnumWindows(scan_top, (LPARAM) &s);
	while ((h = FindWindowExA(HWND_MESSAGE, h, NULL, NULL)) != NULL)
		scan_one(h, &s);

	if (s.destroyed)
		dbg("%s: destroyed %d window(s) it left behind", file, s.destroyed);
	if (s.foreign)
	{
		dbg("%s: %d window procedure(s) still installed - DLL kept loaded", file, s.foreign);
		return;
	}
	FreeLibrary(inst);
	dbg("%s: unloaded", file);
}

// Stops a running Config thread; returns 0 if it would not stop.
static int stop_config_thread(struct modlisttype *temp)
{
	if (!temp->configThreadHandle)
		return 1;
	if (WaitForSingleObject(temp->configThreadHandle, 0) != WAIT_OBJECT_0)
	{
		PostThreadMessage(temp->configThreadId, WM_QUIT, 0, 0);
		if (wait_pumping(temp->configThreadHandle, 5000) != WAIT_OBJECT_0)
		{
			dbg("%s: configuration window did not close", temp->dllPath);
			return 0;
		}
	}
	CloseHandle(temp->configThreadHandle);
	temp->configThreadHandle = NULL;
	temp->configThreadId = 0;
	return 1;
}

// Quits and unloads a node that is no longer linked into modlist.
static void node_release(struct modlisttype *temp)
{
	struct hcall c;

	if (!stop_config_thread(temp))
	{
		// its Config dialog still runs on another thread: leave everything
		// alive rather than pull the code from under it
		dbg("%s: left loaded (config thread still running)", temp->dllPath);
		return;
	}

	if (!temp->crashed && (temp->dllType == 1 ? (void *) temp->module.v1 : (void *) temp->module.v2))
	{
		memset(&c, 0, sizeof(c));
		if (temp->dllType == 1)
		{
			c.op = HC_QUIT1;
			c.fn = (void *) temp->module.v1->Quit;
			c.p = temp->module.v1;
		}
		else
		{
			c.op = HC_QUIT2;
			c.fn = (void *) temp->module.v2->Quit;
			c.p = temp->module.v2;
		}
		if (hcall_run(&c, temp->dllPath) == 0)
			temp->crashed = 1;
		else
			dbg("%s: Quit done", temp->dllPath);
	}

	if (temp->crashed)
		dbg("%s: kept loaded (it crashed, unloading could crash the player)", temp->dllPath);
	else
		safe_free(temp->dllInst, temp->dllPath);

	free(temp->dllPath);
	free(temp);
}

// Loads a list in plugin.ini format ("file,module,enabled file2,...").
// Reasons for skipped plug-ins are appended to fail (may be NULL).
static void load_plugin_list(const char *list, char *fail, size_t failsize)
{
	char *copy = _strdup(list ? list : "");
	char *token, *token2, *tokenp;
	char err[300];
	char line[MAX_PATH + 320];

	if (!copy)
		return;

	token = strtok(copy, " ");
	while (token)
	{
		int module = 0;
		BOOL enabled = TRUE;

		token2 = token;
		while (*token != ',' && *token != '\0')
			token++;

		if (*token != '\0')
		{
			struct dsplib L;
			struct modlisttype *n;
			int why;

			*token = '\0';
			tokenp = ++token;

			while (*token != ',' && *token != '\0')
				token++;

			if (*token != '\0')
			{
				*token = '\0';
				token++;
			}

			module = atoi(tokenp);
			if (*token != '\0')
				enabled = atoi(token) != 0;

			n = NULL;
			if (lib_open(&L, token2, err, sizeof(err)))
			{
				n = node_create(&L, module, enabled, err, sizeof(err), &why);
				lib_close(&L);		// no-op on success (inst moved to the node)
			}
			if (n)
				node_append(n);
			else
			{
				dbg("skipped %s,%d: %s", token2, module, err);
				if (fail)
				{
					sfmt(line, sizeof(line), "%s: %s\n", token2, err);
					scat(fail, line, failsize);
				}
			}
		}

		token = strtok(NULL, " ");
	}
	free(copy);
}

// Builds the plugin.ini list of the current chain (malloc'd).
static char *build_plugin_list(void)
{
	struct modlisttype *temp;
	size_t size = 1;
	char *list;
	char curridx[32];

	for (temp = modlist; temp; temp = temp->next)
		size += strlen(temp->dllPath) + 32;
	list = (char *) malloc(size);
	if (!list)
		return NULL;
	*list = '\0';

	for (temp = modlist; temp; temp = temp->next)
	{
		if (temp != modlist)
			scat(list, " ", size);
		scat(list, temp->dllPath, size);
		sfmt(curridx, sizeof(curridx), ",%d,%d", temp->dllModule, temp->dllModuleEn ? 1 : 0);
		scat(list, curridx, size);
	}
	return list;
}

// Unlinks the whole chain (under the lock) and releases every node.
static void clear_chain(void)
{
	struct modlisttype *temp, *next;

	chain_lock_ui();
	temp = modlist;
	modlist = NULL;
	chain_unlock();

	scrollcount = 0;
	scrollindex = -1;
	scrollstart = 0;

	while (temp)
	{
		next = temp->next;
		node_release(temp);
		temp = next;
	}
}

// Toggle windowshade mode
void windowshade(HWND hDlg)
{
	RECT r;

	HDC hdcSource;
	HDC hdcDest;
	HGDIOBJ oldBmp;

	hdcDest = GetWindowDC(hDlg);
	hdcSource = skin_dc(hdcDest, &oldBmp);	// 0.9905

	if (windowshademode)
	{
		BitBlt(hdcDest,
			0,
			0,
			275, 116,
			hdcSource,
			0, 0, 
			SRCCOPY);
	}
	else
	{
		BitBlt(hdcDest,
			0,
			0,
			275, 14,
			hdcSource,
			0, 128, 
			SRCCOPY);
	}

	skin_dc_done(hdcSource, oldBmp); 
	ReleaseDC(hDlg, hdcDest);
	
	if (windowshademode)
	{
		GetWindowRect(hDlg, &r);
		if (windowdocked == 1)		
			r.top -= 116 - 14;
		MoveWindow(hDlg, 
			r.left,
			r.top,
			275,
			116,
			TRUE);

		butTab[8].xr = 264;
		butTab[8].yr = 3;
		butTab[8].xp = 1;
		butTab[8].yp = 156;
	}	
	else
	{
		GetWindowRect(hDlg, &r);
		if (windowdocked == 1)
			r.top += 116 - 14;
		MoveWindow(hDlg, 
			r.left,
			r.top,
			275,
			14,
			TRUE);

		butTab[8].xr = 264;
		butTab[8].yr = 131;
		butTab[8].xp = 10;
		butTab[8].yp = 156;
	}
	windowshademode = !windowshademode;
	GetWindowRect(hwndWinamp, &clickWinamp);
	GetWindowRect(hDlg, &muchrect);
	clickMuch = muchrect;
}

// Draw a button, in a state
void DrawButton(int butnum, BOOL pressed)
{
	HDC hdcSource;
	HDC hdcDest;
	HGDIOBJ oldBmp;
	
	hdcDest = GetWindowDC(mainDialog);
	hdcSource = skin_dc(hdcDest, &oldBmp);	// 0.9905

	if (pressed)
	{
		BitBlt(hdcDest,
			butTab[butnum].x,
			butTab[butnum].y,
			butTab[butnum].sx, butTab[butnum].sy,
			hdcSource,
			butTab[butnum].xp, butTab[butnum].yp, 
			SRCCOPY);
	}
	else
	{
		BitBlt(hdcDest,
			butTab[butnum].x,
			butTab[butnum].y,
			butTab[butnum].sx, butTab[butnum].sy,
			hdcSource,
			butTab[butnum].xr, butTab[butnum].yr,
			SRCCOPY);
	}

	skin_dc_done(hdcSource, oldBmp); 
	ReleaseDC(mainDialog, hdcDest);
}

// Class info
char szWindowClass[] = "MuchFX2Class";
#define WIND_BORDER 10

// Main thread proc
// 2026: WINAPI (stdcall) as CreateThread requires (was cdecl); creates its
// message queue first, signals uiReady, always runs closeup(), and drops
// the reference that keeps this DLL loaded only as its very last action.
static DWORD WINAPI mainProc(LPVOID lpParam)
{
	WNDCLASSA wc;
	MSG msg;
	POINT p;
	BOOL classOk;

	(void) lpParam;

	// make sure PostThreadMessage from quit() can never be lost
	PeekMessageA(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);

	memset(&wc, 0, sizeof(wc));
	wc.style = CS_DBLCLKS;
	wc.lpfnWndProc = GetMain;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = 0;
	wc.hInstance = g_hInst;
	wc.hIcon = 0;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = 0;
	wc.lpszMenuName = NULL;
	wc.lpszClassName = szWindowClass;

	classOk = RegisterClassA(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
	if (!classOk)
		dbg("RegisterClass failed (error %lu)", GetLastError());

// Setup position

	if (classOk)
	{
		p = startup();

		mainDialog = CreateWindowA(szWindowClass, "MuchFX\xb2"
			, DS_MODALFRAME | WS_POPUP
			, p.x, p.y, 275, 116, hwndWinamp, NULL
			, g_hInst, (LPVOID)NULL);
		dbg("stacker window %p at %ld,%ld", (void *) mainDialog, p.x, p.y);
	}

	if (mainDialog)
	{
		DWORD tid;

		startup2();

		ShowWindow(mainDialog,SW_SHOW);
		UpdateWindow(mainDialog);

		startup3();

		// 2026: only a hook on Winamp's own thread; with thread id 0 this
		// would have become a system-wide hook injected into every program.
		tid = hwndWinamp ? GetWindowThreadProcessId(hwndWinamp, NULL) : 0;
		dragHook = tid ? SetWindowsHookExA(WH_CALLWNDPROC, CallWndProc, g_hInst, tid) : NULL;

		mainAccel = LoadAccelerators(g_hInst, MAKEINTRESOURCE(IDR_ACCELERATOR));

		if (startupFailures)
			PostMessageA(mainDialog, WM_MFX_SHOWFAILURES, 0, 0);
	}

	SetEvent(uiReady);

	if (mainDialog)
	{
		// the almighty Windows message loop:

		while (GetMessage (&msg, NULL, 0, 0) > 0)
		{
			// 2026: the stacker's keyboard shortcuts (Delete, Space, +, ...)
			// only for the stacker window, not for windows of hosted plug-ins
			// that live on this thread.
			if (msg.hwnd == mainDialog || IsChild(mainDialog, msg.hwnd))
			{
				if (mainAccel && TranslateAccelerator(mainDialog, mainAccel, &msg))
					continue;
				if (IsDialogMessage(mainDialog, &msg))
					continue;
			}
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}

	// close up shop

	closeup();		// 2026: no-op if WM_CLOSE already did it

	if (dragHook)
		UnhookWindowsHookEx(dragHook);
	dragHook = NULL;

	if (mainDialog && IsWindow(mainDialog))
		DestroyWindow(mainDialog);
	mainDialog = NULL;

	UnregisterClassA(szWindowClass, g_hInst);

	dbg("UI thread finished");

	if (selfPin)
	{
		HMODULE m = selfPin;

		selfPin = NULL;
		FreeLibraryAndExitThread(m, 0);		// does not return
	}
	return 0;
}

// configuration. Passed this_mod, as a "this" parameter. Allows you to make one configuration
// function that shares code for all your modules (you don't HAVE to use it though, you can make
// config1(), config2(), etc...)
void config(struct winampDSPModule *this_mod)
{
	MessageBox(this_mod->hwndParent,"This plug-in is not configurable. To load, press OK or APPLY.",
		PROGRAMNAME,MB_OK | MB_ICONEXCLAMATION);
}

// Initialization
POINT startup(void)
{
	char tempstring[512] = "";
	POINT p;
	RECT r;

	// 2026: p was used uninitialised when no position was saved yet;
	// default is just below Winamp's main window.
	p.x = 0;
	p.y = 0;
	if (hwndWinamp && GetWindowRect(hwndWinamp, &r))
	{
		p.x = r.left;
		p.y = r.bottom;
	}

	ini_get("Window", tempstring, sizeof(tempstring));

	if (sscanf(tempstring, "%ld,%ld", &p.x, &p.y) == 2)
	{
		GetWindowRect(GetDesktopWindow(), &r);

		if (p.x < 0)
		{
			p.x = 0;
			windowdocked = 0;
		}
		if (p.y < 0)
		{
			p.y = 0;
			windowdocked = 0;
		}
		if (p.x > (r.right - 275))
		{
			p.x = (r.right - 275);
			windowdocked = 0;
		}
		if (p.y > (r.bottom - 116))
		{
			p.y = (r.bottom - 116);
			windowdocked = 0;
		}
	}

	return p;
}

// Mo initialization
void startup2(void)
{
	char tempstring[512] = "";

	ini_get("WindowDocked", tempstring, sizeof(tempstring));
	windowdocked = atoi(tempstring);

	ini_get("WindowShade", tempstring, sizeof(tempstring));
	windowshademode = atoi(tempstring);
	if (windowshademode && mainDialog)		// 2026: never paint on the desktop DC
	{
		windowshademode = FALSE;
		windowshade(mainDialog);
	}
	else
	{
		windowshademode = FALSE;
		GetWindowRect(mainDialog, &muchrect);
	}

	GetWindowRect(hwndWinamp, &clickWinamp);
	clickMuch = muchrect;
}

// And mo initialization
// 2026: loads the saved chain through load_plugin_list(); plug-ins that fail
// are skipped and listed in one message after start-up.
void startup3(void)
{
	char *list = (char *) malloc(16384);
	char *fail = (char *) malloc(4096);

	if (!list || !fail)
	{
		free(list);
		free(fail);
		return;
	}
	*fail = '\0';

	ini_get("Plugins", list, 16384);
	dbg("saved chain: \"%s\"", list);
	load_plugin_list(list, fail, 4096);
	free(list);

	if (*fail)
		startupFailures = fail;
	else
		free(fail);
}

// Adds node w/ data to cache
void addcache(const char *dllPath, const char *description, BOOL addToFile)
{
	struct dspcachetype *temp;
	char *s;

	temp = (struct dspcachetype *) calloc(1, sizeof(struct dspcachetype));
	if (!temp)
		return;

	temp->dllPath = _strdup(dllPath);
	temp->description = _strdup(description);
	if (!temp->dllPath || !temp->description)
	{
		free(temp->dllPath);
		free(temp->description);
		free(temp);
		return;
	}
	// 2026: tabs/newlines would corrupt the tab separated cache file
	for (s = temp->description; *s; s++)
		if (*s == '\t' || *s == '\r' || *s == '\n')
			*s = ' ';

	temp->next = dspcache;
	dspcache = temp;

	if (addToFile)
	{
		FILE *fp;

		fp = fopen(cache_pic, "a");

		if (fp)
		{
			// 2026: was sprintf into a 256 byte stack buffer (overflow with
			// long descriptions)
			fprintf(fp, "%s\t%s\n", temp->dllPath, temp->description);
			fclose(fp);
		}
		else
			dbg("cannot write %s", cache_pic);
	}
	return;
}

static const char *findcache(const char *file)
{
	struct dspcachetype *temp;

	for (temp = dspcache; temp; temp = temp->next)
		if (!lstrcmpiA(file, temp->dllPath))
			return temp->description;
	return NULL;
}

// Deletes the cache
void removecache(void)
{
	struct dspcachetype *temp;
	struct dspcachetype *next;

	temp = dspcache;

	while (temp)
	{
		next = temp->next;

		free(temp->dllPath);
		free(temp->description);
		free(temp);

		temp = next;
	}

	dspcache = NULL;
}

static void loadcache(const char *path)
{
	FILE *fp = fopen(path, "rt");
	char tempstring[1024];

	if (!fp)
		return;
	while (fgets(tempstring, sizeof(tempstring), fp))
	{
		char *token, *token2;

		token = strtok(tempstring, "\t");
		if (token)
		{
			token2 = strtok(NULL, "\r\n");
			if (token2 && !findcache(token))
				addcache(token, token2, FALSE);
		}
	}
	fclose(fp);
}

// Init's MuchFX
int init(struct winampDSPModule *this_mod)
{
	if (mainThreadHandle == NULL)
	{
		char legacy_pic[MAX_PATH + 16];
		int skin;

		hwndWinamp = find_winamp(this_mod->hwndParent);
		setup_paths();
		dbg_setup();
		dbg("==== %s init: host window %p (given %p), dll %s", PROGRAMNAME,
			(void *) hwndWinamp, (void *) this_mod->hwndParent, g_dllFile);
		dbg("settings %s, cache %s, plug-ins from %s", plugin_ini, cache_pic, plugindir);

		modlist = NULL;
		dspcache = NULL;
		windowEnable = TRUE;
		scrollstart = 0;
		scrollindex = -1;
		scrollcount = 0;
		closedUp = FALSE;
		free(startupFailures);
		startupFailures = NULL;

		loadcache(cache_pic);
		sfmt(legacy_pic, sizeof(legacy_pic), "%s\\dsp_mfx2.pic", plugindir);
		if (lstrcmpiA(legacy_pic, cache_pic) != 0)
			loadcache(legacy_pic);

		// 0.9905: the skin chosen in plugin.ini, classic if that fails;
		// the list colours come from skinTab[] (were read from the bitmap)
		skin = skin_from_ini();
		dbg("skin: %s", (skin == SKIN_CUSTOM) ? customDefaults.key : skinTab[skin].key);
		hFont = CreateFont(13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
			VARIABLE_PITCH | FF_SWISS, "Arial");
		if (!load_skin(skin) && (skin == SKIN_CLASSIC || !load_skin(SKIN_CLASSIC)))
		{
			dbg("skin bitmap missing - init failed");
			removecache();
			if (hFont)
				DeleteObject(hFont);
			hFont = NULL;
			return 1;
		}

		// 2026: the UI thread holds its own reference on this DLL, so the
		// code cannot be unloaded under its window procedure, hook or Add
		// dialog (the WACUP crash: executing in an already unloaded DLL).
		selfPin = NULL;
		if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
				(LPCSTR) &mainDialog, &selfPin))
			selfPin = NULL;

		uiReady = CreateEventA(NULL, TRUE, FALSE, NULL);
		mainThreadHandle = CreateThread(NULL, 0, mainProc, NULL, 0, &mainThreadId);
		if (!mainThreadHandle)
		{
			dbg("CreateThread failed (error %lu)", GetLastError());
			if (selfPin)
				FreeLibrary(selfPin);
			selfPin = NULL;
			if (uiReady)
				CloseHandle(uiReady);
			uiReady = NULL;
		}
	}

	return (mainThreadHandle == 0);
}

// We close da shop
// 2026: unlinks the chain under the lock before calling any Quit, so the
// playback thread can never run a module that is being unloaded.
void closeup(void)
{
	char tempstring[64];
	char *list;

	if (closedUp)
		return;
	closedUp = TRUE;
	dbg("closeup: saving settings and unloading %d plug-in(s)", scrollcount);

	if (muchrect.right > muchrect.left)		// window was shown
	{
		sfmt(tempstring, sizeof(tempstring), "%ld,%ld", muchrect.left, muchrect.top);
		ini_put("Window", tempstring);

		sfmt(tempstring, sizeof(tempstring), "%d", windowshademode);
		ini_put("WindowShade", tempstring);

		sfmt(tempstring, sizeof(tempstring), "%d", windowdocked);
		ini_put("WindowDocked", tempstring);
	}

	list = build_plugin_list();
	if (list)
	{
		ini_put("Plugins", list);
		free(list);
	}

	// Unload DLL's
	clear_chain();
}

// quit (opposite of init()). Destroys the window, unregisters the window class
// 2026: posts instead of sends, waits while still answering messages sent
// to Winamp's thread, and never waits forever.
void quit(struct winampDSPModule *this_mod)
{
	(void) this_mod;

	if (mainThreadHandle == NULL)
		return;
	dbg("quit()");

	if (uiReady)
		wait_pumping(uiReady, 30000);
	if (mainDialog)
		PostMessageA(mainDialog, WM_CLOSE, 0, 0);
	PostThreadMessage(mainThreadId, WM_QUIT, 0, 0);

	if (wait_pumping(mainThreadHandle, 30000) != WAIT_OBJECT_0)
	{
		// The thread keeps this DLL loaded itself, so giving up is safe.
		dbg("quit: UI thread did not stop within 30 s, giving up");
		return;
	}

	CloseHandle(mainThreadHandle);
	mainThreadHandle = NULL;
	if (uiReady)
		CloseHandle(uiReady);
	uiReady = NULL;

	removecache();
	free(startupFailures);
	startupFailures = NULL;

	// 0.9904: work buffers of modify_samples (under the lock, in case the
	// host still delivers a block during shutdown)
	EnterCriticalSection(&chainLock);
	free(chainBuf);
	chainBuf = NULL;
	chainCap = 0;
	free(carryBuf);
	carryBuf = NULL;
	carryCap = carryLen = 0;
	LeaveCriticalSection(&chainLock);

	DeleteObject(hFont);
	hFont = NULL;
	free_skin();		// 0.9905: bitmap and list brushes

	dbg("quit: done");
}

// YEAH. This is the only useful code (?)
// 2026 (0.9904): runs on Winamp's playback thread.
//  o The chain runs in a private buffer, not in the host's buffer.  The
//    host (the input plug-in) only guarantees room for 2 x numsamples; a
//    tempo plug-in in a chain can produce more than that (and may even
//    write more than 2 x its own input), which overran the host's heap
//    buffer.  Before each module the private buffer is grown to at least
//    8 x that module's input + 8192 frames.
//  o Each module gets the count the previous module returned; the final
//    count goes back to the host, at most 2 x the original numsamples.
//    Anything beyond that is carried over and delivered first on the next
//    call (capped at about 2 s of audio).  Returning 0 or fewer samples
//    than given is legal and passed on.
//  o The chain is walked under chainLock, every call is exception-guarded,
//    and a module that faults is disabled for good.
//  o With the debug file present, one line per second at most lists the
//    sample counts in/out per module.
//  The 0.9902 loop also passed each module's count to the next one and
//  returned the last count, but worked in place in the host's buffer
//  without any limit (and without a lock).
// (work buffers: see "0.9904" globals near the top)

// grows a buffer to at least need bytes, keeping keep bytes of content
static int grow(char **buf, size_t *cap, size_t need, size_t keep)
{
	char *n;

	if (*cap >= need)
		return 1;
	need += need / 2;
	n = (char *) malloc(need);
	if (!n)
		return 0;
	if (*buf && keep)
		memcpy(n, *buf, keep);
	free(*buf);
	*buf = n;
	*cap = need;
	return 1;
}

int modify_samples(struct winampDSPModule *this_mod, short int *samples, int numsamples, int bps, int nch, int srate)
{
	static int lastBps, lastNch, lastSrate;
	static DWORD lastLog;
	static long hostIn, hostOut, logCalls;
	struct modlisttype *temp;
	struct hcall c;
	char logline[900];
	int orig = numsamples;
	int crashed = 0;
	int fb;						// bytes per sample frame
	size_t outCap, n, out;
	BOOL wantLog = FALSE;

	(void) this_mod;

	if (numsamples <= 0 || nch <= 0 || nch > 32 || bps <= 0 || bps > 64 || !samples)
		return numsamples;
	fb = nch * ((bps + 7) / 8);

	if (bps != lastBps || nch != lastNch || srate != lastSrate)
	{
		lastBps = bps;
		lastNch = nch;
		lastSrate = srate;
		dbg("audio format: %d Hz, %d bit, %d channel(s), %d samples per block", srate, bps, nch, numsamples);
	}

	EnterCriticalSection(&chainLock);

	if (bps != carryBps || nch != carryNch || srate != carrySrate)
	{
		carryLen = 0;			// never mix formats
		carryBps = bps;
		carryNch = nch;
		carrySrate = srate;
	}

	if (!grow(&chainBuf, &chainCap, ((size_t) orig * 8 + 8192) * fb, 0))
	{
		LeaveCriticalSection(&chainLock);
		return numsamples;		// out of memory: pass audio through untouched
	}
	memcpy(chainBuf, samples, (size_t) orig * fb);
	n = (size_t) orig;

	for (temp = modlist; temp != NULL; temp = temp->next)
	{
		if (!temp->dllModuleEn || !temp->ready || temp->crashed)
			continue;
		if (!grow(&chainBuf, &chainCap, (n * 8 + 8192) * fb, n * fb))
			continue;

		memset(&c, 0, sizeof(c));
		if (temp->dllType == 1)
		{
			if (bps != 16)		// Winamp 1.x modules only understand 16 bit
				continue;
			temp->module.v1->sRate = srate;
			temp->module.v1->nCh = nch;
			temp->module.v1->blockSize = (int) n;
			c.op = HC_MODIFY1;
			c.fn = (void *) temp->module.v1->ModifySamples;
			c.p = temp->module.v1;
			c.samples = (short *) chainBuf;
		}
		else
		{
			c.op = HC_MODIFY2;
			c.fn = (void *) temp->module.v2->ModifySamples;
			c.p = temp->module.v2;
			c.samples = (short *) chainBuf;
			c.numsamples = (int) n;
			c.bps = bps;
			c.nch = nch;
			c.srate = srate;
		}

		temp->sumIn += (long) n;
		switch (hcall_run(&c, temp->dllPath)) {
		case 1:
			if (temp->dllType == 2)
			{
				size_t capFrames = chainCap / fb;

				if (c.ret < 0)
					dbg("%s: ModifySamples returned %d - ignored", temp->dllPath, (int) c.ret);
				else if ((size_t) c.ret > capFrames)
				{
					dbg("%s: ModifySamples returned %d for %d samples - cut to %d",
						temp->dllPath, (int) c.ret, (int) n, (int) capFrames);
					n = capFrames;
				}
				else
					n = (size_t) c.ret;
			}
			break;
		default:		// 0 = exception, -1 = code pointer became invalid
			temp->crashed = 1;
			crashed = 1;
			break;
		}
		temp->lastIn = c.numsamples ? c.numsamples : (int) n;
		temp->lastOut = (int) n;
		temp->sumOut += (long) n;
	}

	// hand back at most 2 x the original count: carried-over audio first
	outCap = (size_t) orig * 2;
	if (carryLen)
	{
		size_t take = carryLen / fb;

		if (take > outCap)
			take = outCap;
		memcpy(samples, carryBuf, take * fb);
		memmove(carryBuf, carryBuf + take * fb, carryLen - take * fb);
		carryLen -= take * fb;
		out = take;
	}
	else
		out = 0;

	{
		size_t room = outCap - out;
		size_t now = (n < room) ? n : room;

		memcpy((char *) samples + out * fb, chainBuf, now * fb);
		out += now;
		if (n > now)
		{
			size_t rest = (n - now) * fb;
			size_t maxCarry = (size_t) (srate > 0 && srate < 768000 ? srate : 48000) * 2 * fb;

			if (carryLen + rest > maxCarry)
			{
				dbg("carry-over full: dropping %d samples", (int) ((carryLen + rest - maxCarry) / fb));
				rest = (maxCarry > carryLen) ? maxCarry - carryLen : 0;
			}
			if (rest && grow(&carryBuf, &carryCap, carryLen + rest, carryLen))
			{
				memcpy(carryBuf + carryLen, chainBuf + now * fb, rest);
				carryLen += rest;
			}
		}
	}

	// once per second at most: sample counts per module (debug file only)
	hostIn += orig;
	hostOut += (long) out;
	logCalls++;
	if (dbgOn && GetTickCount() - lastLog >= 1000)
	{
		lastLog = GetTickCount();
		wantLog = TRUE;
		sfmt(logline, sizeof(logline), "counts/s: host in %ld out %ld (%ld calls, last %d->%d, carry %d)",
			hostIn, hostOut, logCalls, orig, (int) out, (int) (carryLen / fb));
		for (temp = modlist; temp; temp = temp->next)
		{
			char part[160];

			sfmt(part, sizeof(part), " | %s%s in %ld out %ld (last %d->%d)", temp->dllPath,
				temp->crashed ? " [crashed]" : (!temp->dllModuleEn || !temp->ready) ? " [off]" : "",
				temp->sumIn, temp->sumOut, temp->lastIn, temp->lastOut);
			scat(logline, part, sizeof(logline));
			temp->sumIn = temp->sumOut = 0;
		}
		hostIn = hostOut = logCalls = 0;
	}

	LeaveCriticalSection(&chainLock);

	if (wantLog)
		dbg("%s", logline);
	if (crashed && mainDialog)
		PostMessageA(mainDialog, WM_MFX_PLUGINCRASH, 0, 0);

	return (int) out;
}

// 2026: tells the user (once per module) that a hosted plug-in faulted.
static void report_crashes(void)
{
	struct modlisttype *temp;
	char text[2048];

	*text = '\0';
	for (temp = modlist; temp; temp = temp->next)
		if (temp->crashed && !temp->crashReported)
		{
			char line[400];

			temp->crashReported = 1;
			sfmt(line, sizeof(line), "%s (%s)\n", temp->description, temp->dllPath);
			scat(text, line, sizeof(text));
		}
	if (!*text)
		return;
	scat(text, "\nThis plug-in crashed and has been switched off. It stays loaded "
		"until the player is restarted; remove it from the list.", sizeof(text));
	InvalidateRect(mainDialog, NULL, FALSE);
	MessageBox(mainDialog, text, PROGRAMNAME, MB_OK | MB_ICONSTOP);
}

// CAPTAIN CLAW WAS HERE.
LRESULT CALLBACK CallWndProc(int nCode, WPARAM wParam, LPARAM lParam)
{
	if (nCode < 0)  /* do not process message */
		return CallNextHookEx(dragHook, nCode, wParam, lParam);


	if (windowdocked)
	{
		if (nCode == HC_ACTION)
		{
			if (((CWPSTRUCT *)lParam)->hwnd == hwndWinamp)
			{
				switch (((CWPSTRUCT *)lParam)->message) {
				case WM_MOVE:					
					{
						RECT r;

						GetWindowRect(hwndWinamp, &r);
						r.left = clickMuch.left + r.left - clickWinamp.left;
						r.top = clickMuch.top + r.top - clickWinamp.top;

						if (windowshademode) 
							MoveWindow(mainDialog, r.left, r.top, 275, 14, TRUE);
						else 
							MoveWindow(mainDialog, r.left, r.top, 275, 116, TRUE);

						GetWindowRect(mainDialog, &muchrect);
					}
					break;

				case WM_SIZE:
					{
						RECT winamprect;

						GetWindowRect(hwndWinamp, &winamprect);

						switch (windowdocked) {
						case 1:
							if (windowshademode) 
								MoveWindow(mainDialog, winamprect.left, winamprect.top-14, 275, 14, TRUE);
							else 
								MoveWindow(mainDialog, winamprect.left, winamprect.top-116, 275, 116, TRUE);
							break;
						case 2:
							if (windowshademode) 
								MoveWindow(mainDialog, winamprect.right, winamprect.top, 275, 14, TRUE);
							else 
								MoveWindow(mainDialog, winamprect.right, winamprect.top, 275, 116, TRUE);
							break;
						case 3:
							if (windowshademode) 
								MoveWindow(mainDialog, winamprect.left, winamprect.bottom, 275, 14, TRUE);
							else 
								MoveWindow(mainDialog, winamprect.left, winamprect.bottom, 275, 116, TRUE);
							break;
						case 4:
							if (windowshademode) 
								MoveWindow(mainDialog, winamprect.left-275, winamprect.top, 275, 14, TRUE);
							else 
								MoveWindow(mainDialog, winamprect.left-275, winamprect.top, 275, 116, TRUE);
							break;
						}

						GetWindowRect(hwndWinamp, &clickWinamp);
						GetWindowRect(mainDialog, &muchrect);
						clickMuch = muchrect;
					}
					break;
				}
			}        
		}	
	}

    return CallNextHookEx(dragHook, nCode, wParam, lParam);
}

//
//  FUNCTION: GetMain(HWND, UINT, UINT, LONG)
//
//  MESSAGES:
//	
//	WM_INITDIALOG - intializes the page
//	WM_NOTIFY - processes the notifications sent to the page
//	WM_COMMAND - saves the id of the choice selected
//
LRESULT CALLBACK GetMain(
	HWND hDlg,
	UINT message,
	WPARAM wParam,
	LPARAM lParam)
{
	RECT rItem;
	RECT wItem;
	RECT r2Item;
	POINT cpnt, cpnt2;

	int i;
	int newX, newY;

	switch (message) {
    case WM_ENABLE:
        if (windowEnable)
        {
            EnableWindow(hDlg, TRUE);
            SetFocus(hDlg);
			SetActiveWindow(hDlg);
        }
        else
			windowEnable = TRUE;

        break;
	case WM_SETFOCUS:
		{
			HDC hdcSource;
			HDC hdcDest;
			HGDIOBJ oldBmp;

			windowfocus = TRUE;

			hdcDest = GetWindowDC(hDlg);
			hdcSource = skin_dc(hdcDest, &oldBmp);	// 0.9905

			BitBlt(hdcDest,
				0,
				0,
				275, windowshademode ? 14 : 12,
				hdcSource,
				0, windowshademode ? 128 : 0, 
				SRCCOPY);

			skin_dc_done(hdcSource, oldBmp); 
			ReleaseDC(hDlg, hdcDest);
		}
		break;
	case WM_KILLFOCUS:
		{
			HDC hdcSource;
			HDC hdcDest;
			HGDIOBJ oldBmp;

			windowfocus = FALSE;

			hdcDest = GetWindowDC(hDlg);
			hdcSource = skin_dc(hdcDest, &oldBmp);	// 0.9905

			BitBlt(hdcDest,
				0,
				0,
				275, windowshademode ? 14 : 12,
				hdcSource,
				0, windowshademode ? 142 : 116,
				SRCCOPY);

			skin_dc_done(hdcSource, oldBmp); 
			ReleaseDC(hDlg, hdcDest);
		}
		break;
	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case IDC_BUTTONADD: 
			windowEnable = FALSE;
			DialogBox(g_hInst, MAKEINTRESOURCE(IDD_DIALOGADD), mainDialog, GetAdd); 
			break;
		case IDC_BUTTONRELOAD: 
			reloadnode(); 
			break;
		case IDC_BUTTONREM: 
			removenode(); 
			break;
		case IDC_BUTTONCONFIG: 
			confignode(); 
			break;
		case IDC_BUTTONUP: 
			if (scrollindex > 0)
			{
				scrollindex--;
				if (scrollindex < scrollstart)
					scrollstart--;
			}
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONDOWN: 
			if (scrollindex < (scrollcount - 1))
			{
				scrollindex++;
				if (scrollindex > (scrollstart + 3))
					scrollstart++;
			}
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONSCRLUP: 
			if (scrollstart)
			{
				scrollstart--;
				if (scrollindex > (scrollstart + 3))
					scrollindex = scrollstart + 3;
			}
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONSCRLDOWN:
			if (scrollstart < (scrollcount - 4))
			{
				scrollstart++;
				if (scrollindex < scrollstart)
					scrollindex = scrollstart;
			}
			InvalidateRect(mainDialog, NULL, FALSE);
			break;		
		case IDC_BUTTONHOME:
			scrollstart = 0;
			if (scrollcount)
				scrollindex = 0;
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONEND:
			if (scrollcount)
			{
				if (scrollcount > 4)
					scrollstart = scrollcount - 4;
				scrollindex = scrollcount - 1;
			}
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONPGUP:
			if (scrollindex != scrollstart)
				scrollindex = scrollstart;
			else
			{
				scrollstart -= 4;
				scrollindex -= 4;
				if (scrollstart < 0)
				{
					scrollstart = 0;
					scrollindex = 0;
				}
			}			
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONPGDN:
			if (scrollindex != (scrollstart + 3))
			{
				scrollindex = scrollstart + 3;
				if (scrollindex > (scrollcount - 1))
				{
					scrollindex = scrollcount - 1;
					scrollstart = scrollcount - 4;
					if (scrollstart < 0)
						scrollstart = 0;
				}
			}
			else
			{
				scrollstart += 4;
				scrollindex += 4;
				if (scrollstart >= (scrollcount - 4))
				{
					scrollstart = scrollcount - 4;
					scrollindex = scrollcount - 1;
				}
			}			
			InvalidateRect(mainDialog, NULL, FALSE);
			break;
		case IDC_BUTTONMOVEUP:
			movenodeup();
			break;
		case IDC_BUTTONMOVEDOWN:
			movenodedown();
			break;
		case IDC_BUTTONSEL:	
			selectnode();
			break;
		case IDC_BUTTONLOAD: 
			windowEnable = FALSE;
			loadlist(); 
			break;
		case IDC_BUTTONSAVE: 
			windowEnable = FALSE;
			savelist(); 
			break;
		case IDC_BUTTONABOUT: 	
			windowEnable = FALSE;
			DialogBox(g_hInst, MAKEINTRESOURCE(IDD_DIALOGABOUT), mainDialog, GetAbout);
			break;
		default:
			return SendMessage(hwndWinamp,message,wParam,lParam);
		}
		return 0;

	case WM_USER:
	case WM_COPYDATA:
		return SendMessage(hwndWinamp,message,wParam,lParam);

	case WM_LBUTTONDBLCLK:
		cpnt.x = LOWORD(lParam);
		cpnt.y = HIWORD(lParam);
// Check windowshade
		rItem.top = 0;
		rItem.bottom = 14;
		rItem.left = 0;
		rItem.right = 263;

		if (PtInRect(&rItem, cpnt))
		{
			windowshade(mainDialog);
			return 0;
		}
// Check for confignode		
		rItem.top = 22;
		rItem.bottom = 74;
		rItem.left = 11;
		rItem.right = 255;

		if (PtInRect(&rItem, cpnt))
		{
			i = (cpnt.y - 22) / 13;
			scrollindex = scrollstart + i;

			rItem.top = 23 + i * 13; 
			rItem.bottom = 34 + i * 13;
			rItem.left = 16;
			rItem.right = 27;

			if (scrollindex >= scrollcount)
				scrollindex = scrollcount - 1;
			else
			{
				if (PtInRect(&rItem, cpnt))
					selectnode();
				else				
					confignode();
			}

			return 0;
		}
		/* fall through - as in 0.9902: a double click elsewhere acts as a click */
	case WM_LBUTTONDOWN:
		cpnt.x = LOWORD(lParam);
		cpnt.y = HIWORD(lParam);
// Check buttons
		for (i = 0; i < 9; i++)
		{
			rItem.top = butTab[i].y;
			rItem.bottom = butTab[i].y + butTab[i].sy;
			rItem.left = butTab[i].x;
			rItem.right = butTab[i].x + butTab[i].sx;

			if (PtInRect(&rItem, cpnt))
			{
				buttonnum = i;
				buttonpress = TRUE;
				DrawButton(buttonnum, TRUE);

				SetCapture(mainDialog);
				return 0;
			}					
		}
// Check scroll
		rItem.top = 22;
		rItem.bottom = 74;
		rItem.left = 11;
		rItem.right = 255;
		if (PtInRect(&rItem, cpnt))
		{
			i = (cpnt.y - 22) / 13;
			scrollindex = scrollstart + i;

			if (scrollindex >= scrollcount)
				scrollindex = scrollcount - 1;

			rItem.top = 23 + i * 13; 
			rItem.bottom = 34 + i * 13;
			rItem.left = 16;
			rItem.right = 27;

			if (PtInRect(&rItem, cpnt))
				selectnode();
			else				
				InvalidateRect(mainDialog, NULL, FALSE);

			scrollenable = TRUE;
			SetCapture(mainDialog);

			return 0;
		}
// Check scroll bar
		rItem.top = 20;
		rItem.bottom = 77;
		rItem.left = 260;
		rItem.right = 268;
		if (PtInRect(&rItem, cpnt))
		{
			scrollbarenable = TRUE;
			
			if (scrollcount > 4)
			{
				scrollstart = (cpnt.y - 20) * (scrollcount - 3) / 57;
				if (scrollindex < scrollstart)
					scrollindex = scrollstart;
				else if (scrollindex > (scrollstart + 3))
					scrollindex = scrollstart + 3;
			}
			else
				scrollstart = 0;

			InvalidateRect(mainDialog, NULL, FALSE);		
			SetCapture(mainDialog);
			return 0;
		}
// Check SCROLL UP
		rItem.top = 79;
		rItem.bottom = 85;
		rItem.left = 258;
		rItem.right = 270;
		if (PtInRect(&rItem, cpnt))
		{
			SendMessage(mainDialog, WM_COMMAND, IDC_BUTTONSCRLUP, 0);
			return 0;
		}
// Check SCROLL DOWN
		rItem.top = 85;
		rItem.bottom = 91;
		rItem.left = 258;
		rItem.right = 270;
		if (PtInRect(&rItem, cpnt))
		{
			SendMessage(mainDialog, WM_COMMAND, IDC_BUTTONSCRLDOWN, 0);
			return 0;
		}
// Check caption
		rItem.top = 0;
		rItem.bottom = 14;
		rItem.left = 0;
		rItem.right = 275;

		if (PtInRect(&rItem, cpnt))
		{
			windowmove = TRUE;
	
			GetWindowRect(mainDialog, &clickWin);
			GetCursorPos(&clickPoint);
			
			clickDim.x = clickWin.right - clickWin.left;
			clickDim.y = clickWin.bottom - clickWin.top;

			SetCapture(mainDialog);
			return 0;
		}
		return 0;

	case WM_LBUTTONUP:		
		if (scrollenable)
		{
			scrollenable = FALSE;
			ReleaseCapture();
			return 0;
		}

		if (scrollbarenable)
		{
			scrollbarenable = FALSE;
			ReleaseCapture();
			InvalidateRect(mainDialog, NULL, FALSE);
			return 0;
		}

		if (buttonpress)
		{
			buttonpress = FALSE;
			ReleaseCapture();				 
			if (buttonnum != -1)
			{						
				DrawButton(buttonnum, FALSE);
			
				switch (buttonnum) {
				case 0:
					windowEnable = FALSE;
					DialogBox(g_hInst, MAKEINTRESOURCE(IDD_DIALOGADD), mainDialog, GetAdd);
					break;
				case 1:
					removenode();
					break;
				case 2:
					confignode();
					break;
				case 3:
					movenodedown();
					break;
				case 4:
					movenodeup();
					break;
				case 5:
					windowEnable = FALSE;
					loadlist();
					break;
				case 6:
					windowEnable = FALSE;
					savelist();
					break;
				case 7:
					windowEnable = FALSE;
					DialogBox(g_hInst, MAKEINTRESOURCE(IDD_DIALOGABOUT), mainDialog, GetAbout);
					break;
				case 8:
					windowshade(mainDialog);
					break;
				}
			}
			return 0;
		}
		
		if (windowmove)
		{
			windowmove = FALSE;
			ReleaseCapture();
			return 0;
		}
		return 0;

	case WM_MOUSEWHEEL:
		if ((short)HIWORD(wParam) > 0) {
			rItem.top = 79;
			rItem.bottom = 85;
			SendMessage(mainDialog, WM_COMMAND, IDC_BUTTONSCRLUP, 0);
		} else {
			rItem.top = 85;
			rItem.bottom = 91;
			SendMessage(mainDialog, WM_COMMAND, IDC_BUTTONSCRLDOWN, 0);
		}
		return 0;

	case WM_MOUSEMOVE: 
		cpnt.x = LOWORD(lParam);
		cpnt.y = HIWORD(lParam);

		if (scrollenable)
		{
			GetCursorPos(&cpnt2);

			cpnt2.y -= muchrect.top;

			rItem.top = 22;
			rItem.bottom = 74;
			rItem.left = 11;
			rItem.right = 255;

			cpnt2.x = 11;
			if (cpnt2.y < 22)
				cpnt2.y = 22;
			else if (cpnt2.y > 73)
				cpnt2.y = 73;

			if (PtInRect(&rItem, cpnt2))
			{
				i = (cpnt2.y - 22) / 13;
				scrollindex = scrollstart + i;

				if (scrollindex >= scrollcount)
					scrollindex = scrollcount - 1;

				InvalidateRect(mainDialog, NULL, FALSE);
			}
			return 0;
		}

		if (scrollbarenable)
		{						
			GetCursorPos(&cpnt2);

			cpnt2.y -= muchrect.top;

			rItem.top = 20;
			rItem.bottom = 77;
			rItem.left = 260;
			rItem.right = 268;

			cpnt2.x = 260;
			if (cpnt2.y < 20)
				cpnt2.y = 20;
			else if (cpnt2.y > 76)
				cpnt2.y = 76;

			if (PtInRect(&rItem, cpnt2))
			{
				if (scrollcount > 4)
				{
					scrollstart = (cpnt2.y - 20) * (scrollcount - 3) / 57;
					if (scrollindex < scrollstart)
						scrollindex = scrollstart;
					else if (scrollindex > (scrollstart + 3))
						scrollindex = scrollstart + 3;
				}
				else
					scrollstart = 0;

				InvalidateRect(mainDialog, NULL, FALSE);		
			}
			return 0;
		}

		if (buttonpress)
		{
			if (buttonnum == -1)
			{
				for (i = 0; i < 9; i++)
				{
					rItem.top = butTab[i].y;
					rItem.bottom = butTab[i].y + butTab[i].sy;
					rItem.left = butTab[i].x;
					rItem.right = butTab[i].x + butTab[i].sx;

					if (PtInRect(&rItem, cpnt))
					{
						buttonnum = i;
						DrawButton(buttonnum, TRUE);
						return 0;
					}					
				}
			}
			else
			{
				rItem.top = butTab[buttonnum].y;
				rItem.bottom = butTab[buttonnum].y + butTab[buttonnum].sy;
				rItem.left = butTab[buttonnum].x;
				rItem.right = butTab[buttonnum].x + butTab[buttonnum].sx;

				if (!PtInRect(&rItem, cpnt))
				{
					DrawButton(buttonnum, FALSE);
					buttonnum = -1;
					return 0;
				}					
			}
			return 0;
		}					

		if (windowmove)
		{
			GetCursorPos(&cpnt2);

			rItem.top		= clickWin.top + cpnt2.y - clickPoint.y;
			rItem.bottom	= clickWin.bottom + cpnt2.y - clickPoint.y;
			rItem.left		= clickWin.left + cpnt2.x - clickPoint.x;
			rItem.right		= clickWin.right + cpnt2.x - clickPoint.x;

			newX = rItem.left;
			newY = rItem.top;

			GetWindowRect(hwndWinamp, &wItem);
// Check for below
			r2Item.top = wItem.bottom - WIND_BORDER;
			r2Item.bottom = wItem.bottom + WIND_BORDER;
			r2Item.left = wItem.left;
			r2Item.right = wItem.right;

			cpnt.x = rItem.left;
			cpnt.y = rItem.top;
			cpnt2.x = rItem.right;
			cpnt2.y = rItem.top;
				
			if (PtInRect(&r2Item, cpnt) || PtInRect(&r2Item, cpnt2))
			{
				GetWindowRect(hwndWinamp, &clickWinamp);
				GetWindowRect(mainDialog, &clickMuch);

				windowdocked = 3;
				newY = wItem.bottom;
				if (rItem.right < wItem.left + WIND_BORDER)
					newX = wItem.left - clickDim.x;
				else if (rItem.left > wItem.left - WIND_BORDER && 
					rItem.left < wItem.left + WIND_BORDER)
					newX = wItem.left;
				else if (rItem.right > wItem.right - WIND_BORDER && 
					rItem.right < wItem.right + WIND_BORDER)
					newX = wItem.right - clickDim.x;
				else if (rItem.left > wItem.right - WIND_BORDER)
					newX = wItem.right;
			}
			else
// Check for above
			{
			r2Item.top = wItem.top - WIND_BORDER;
			r2Item.bottom = wItem.top + WIND_BORDER;
			r2Item.left = wItem.left;
			r2Item.right = wItem.right;

			cpnt.x = rItem.left;
			cpnt.y = rItem.bottom;
			cpnt2.x = rItem.right;
			cpnt2.y = rItem.bottom;
				
			if (PtInRect(&r2Item, cpnt) || PtInRect(&r2Item, cpnt2))
			{
				GetWindowRect(hwndWinamp, &clickWinamp);
				GetWindowRect(mainDialog, &clickMuch);

				windowdocked = 1;
				newY = wItem.top - clickDim.y;
				if (rItem.right < wItem.left + WIND_BORDER)
					newX = wItem.left - clickDim.x;
				else if (rItem.left > wItem.left - WIND_BORDER && 
					rItem.left < wItem.left + WIND_BORDER)
					newX = wItem.left;
				else if (rItem.right > wItem.right - WIND_BORDER && 
					rItem.right < wItem.right + WIND_BORDER)
					newX = wItem.right - clickDim.x;
				else if (rItem.left > wItem.right - WIND_BORDER)
					newX = wItem.right;
			}
			else
// Check for left
			{
			r2Item.top = wItem.top;
			r2Item.bottom = wItem.bottom;
			r2Item.left = wItem.left - WIND_BORDER;
			r2Item.right = wItem.left + WIND_BORDER;

			cpnt.x = rItem.right;
			cpnt.y = rItem.top;
			cpnt2.x = rItem.right;
			cpnt2.y = rItem.bottom;
				
			if (PtInRect(&r2Item, cpnt) || PtInRect(&r2Item, cpnt2))
			{
				GetWindowRect(hwndWinamp, &clickWinamp);
				GetWindowRect(mainDialog, &clickMuch);

				windowdocked = 4;
				newX = wItem.left - clickDim.x;
				if (rItem.bottom < wItem.top + WIND_BORDER)
					newY = wItem.top - clickDim.y;
				else if (rItem.top > wItem.top - WIND_BORDER && 
					rItem.top < wItem.top + WIND_BORDER)
					newY = wItem.top;
				else if (rItem.bottom > wItem.bottom - WIND_BORDER && 
					rItem.bottom < wItem.bottom + WIND_BORDER)
					newY = wItem.bottom - clickDim.y;
				else if (rItem.top > wItem.bottom - WIND_BORDER)
					newY = wItem.bottom;
			}
			else
// Check for right
			{
			r2Item.top = wItem.top;
			r2Item.bottom = wItem.bottom;
			r2Item.left = wItem.right - WIND_BORDER;
			r2Item.right = wItem.right + WIND_BORDER;

			cpnt.x = rItem.left;
			cpnt.y = rItem.top;
			cpnt2.x = rItem.left;
			cpnt2.y = rItem.bottom;
				
			if (PtInRect(&r2Item, cpnt) || PtInRect(&r2Item, cpnt2))
			{
				GetWindowRect(hwndWinamp, &clickWinamp);
				GetWindowRect(mainDialog, &clickMuch);

				windowdocked = 2;
				newX = wItem.right;
				if (rItem.bottom < wItem.top + WIND_BORDER)
					newY = wItem.top - clickDim.y;
				else if (rItem.top > wItem.top - WIND_BORDER && 
					rItem.top < wItem.top + WIND_BORDER)
					newY = wItem.top;
				else if (rItem.bottom > wItem.bottom - WIND_BORDER && 
					rItem.bottom < wItem.bottom + WIND_BORDER)
					newY = wItem.bottom - clickDim.y;
				else if (rItem.top > wItem.bottom - WIND_BORDER)
					newY = wItem.bottom;
			}
			else
				windowdocked = 0;
			}
			}
			}
// Move
			MoveWindow(mainDialog, 
				newX,
				newY,
				clickDim.x,
				clickDim.y,
				TRUE);

			GetWindowRect(mainDialog, &muchrect);
			return 0;
		}
		return 0;

	case WM_PAINT:
		// 0.9905: the list is composed in a back buffer; the skin bitmap
		// itself is no longer drawn into (it was used as the buffer before,
		// which needed a fresh copy on every skin switch).  For the classic
		// and fusion skins the result is the same as in 0.9904.
		{
			PAINTSTRUCT ps;
			HDC hdcDest;

			if ((hdcDest = BeginPaint(hDlg,&ps)) != NULL)
			{
				HDC hdcSource;
				HGDIOBJ oldBmp;

				hdcSource = skin_dc(hdcDest, &oldBmp);

				if (windowfocus)
				{
					BitBlt(hdcDest,
						0,
						0,
						275, windowshademode ? 14 : 12,
						hdcSource,
						0, windowshademode ? 128 : 0, 
						SRCCOPY);
				}
				else
				{
					BitBlt(hdcDest,
						0,
						0,
						275, windowshademode ? 14 : 12,
						hdcSource,
						0, windowshademode ? 142 : 116,
						SRCCOPY);
				}

				if (!windowshademode)
				{					
					const struct skindef *sk = skin_def(skinCur);
					struct modlisttype *temp = modlist;
					HDC hdcBuf = CreateCompatibleDC(hdcDest);
					HBITMAP hbmBuf = CreateCompatibleBitmap(hdcDest, 275, 116);
					RECT r;
					int counter;

					if (hdcBuf && hbmBuf)
					{
						HGDIOBJ oldBuf = SelectObject(hdcBuf, hbmBuf);
						HGDIOBJ oldFont;

						counter = scrollstart;
						while (temp && counter--)		// 2026: bounded walk
							temp = temp->next;

						BitBlt(hdcBuf,
							0,
							12,
							275, 104,
							hdcSource,
							0, 12,
							SRCCOPY);

						oldFont = SelectObject(hdcBuf, hFont);
						SetBkMode(hdcBuf, TRANSPARENT);
						SetTextAlign(hdcBuf, TA_TOP | TA_LEFT);

						for (counter = 0; counter <= 3; counter++)
						{
							r.top = 22 + counter * 13;
							r.bottom = 35 + counter * 13;
							r.left = 11;
							r.right = 255;

							if (counter >= (scrollcount - scrollstart) || !temp)
							{
								if (sk->fillList)
									FillRect(hdcBuf, &r, hBrush1);
							}
							else
							{
								BOOL sel = (counter == (scrollindex - scrollstart));
								BOOL bad = temp->crashed || !temp->ready;

								if (sel)
									FillRect(hdcBuf, &r, hBrush2);
								else if (sk->fillList)
									FillRect(hdcBuf, &r, hBrush1);
			
								BitBlt(hdcBuf,
									16,
									23 + counter * 13,
									11, 11,
									hdcSource,
									// 2026: crashed/unloaded modules are shown switched off
									243 + 12 * ((temp->dllModuleEn && temp->ready && !temp->crashed) ? 1 : 0), 156,
									SRCCOPY);

								r.left = 32;

								// 0.9905: text colour per skin and state
								SetTextColor(hdcBuf, bad ? sk->textBad : sel ? sk->textSel :
									temp->dllModuleEn ? sk->text : sk->textOff);

								// 2026: paint our own copy of the description: the
								// plug-in's string may be gone (crashed/unloaded)
								{
									char label[300];

									sfmt(label, sizeof(label), "%s%s",
										temp->crashed ? "[crashed] " : (!temp->ready ? "[not loaded] " : ""),
										temp->description);
									ExtTextOut(hdcBuf, 32, 22 + counter * 13,
										ETO_CLIPPED,
										&r,
										label,
										(UINT) strlen(label), NULL);
								}

								temp = temp->next;
							}
						}
		
						BitBlt(hdcBuf,
							260,
							18,
							8, 61,
							hdcSource,
							275, 18, 
							SRCCOPY);

						BitBlt(hdcBuf,
							260,
							20 + ( (scrollcount <= 4) ? 0 : 
								(scrollstart > (scrollcount - 4)) ? 40 :
								40 * (scrollstart) / (scrollcount - 4)
									),
							8, 18,
							hdcSource,
							scrollbarenable ? 235 : 227, 156,
							SRCCOPY);

						BitBlt(hdcDest,
							0,
							12,
							275, 104,
							hdcBuf,
							0, 12,
							SRCCOPY);

						SelectObject(hdcBuf, oldFont);
						SelectObject(hdcBuf, oldBuf);
					}
					if (hdcBuf)
						DeleteDC(hdcBuf);
					if (hbmBuf)
						DeleteObject(hbmBuf);
				}
	
				skin_dc_done(hdcSource, oldBmp); 				

				EndPaint(hDlg,&ps);
			}
		}
		return 0;

	case WM_CONTEXTMENU:		// 0.9905: Skin menu
		// not while a button, the list, the scroll bar or the window is
		// being dragged (the mouse is captured then)
		if (GetCapture() == hDlg || buttonpress || windowmove ||
			scrollenable || scrollbarenable)
			return 0;
		{
			POINT pt;

			if (lParam == (LPARAM) -1)		// Shift+F10 / menu key
			{
				RECT wr;

				GetWindowRect(hDlg, &wr);
				pt.x = wr.left + 12;
				pt.y = wr.top + 12;
			}
			else
			{
				pt.x = (short) LOWORD(lParam);	// signed: multi-monitor
				pt.y = (short) HIWORD(lParam);
			}
			skin_menu(hDlg, pt);
		}
		return 0;
	
	case WM_CLOSE:
		closeup();
		break;
	case WM_MFX_PLUGINCRASH:		// 2026
		report_crashes();
		return 0;
	case WM_MFX_SHOWFAILURES:		// 2026
		if (startupFailures)
		{
			char *msg = (char *) malloc(strlen(startupFailures) + 128);

			if (msg)
			{
				sprintf(msg, "These plug-ins could not be loaded and were skipped:\n\n%s",
					startupFailures);
				free(startupFailures);
				startupFailures = NULL;
				MessageBox(hDlg, msg, PROGRAMNAME, MB_OK | MB_ICONEXCLAMATION);
				free(msg);
			}
		}
		return 0;
	case WM_CREATE:
		SetWindowText(hDlg, PROGRAMNAME);
		return 0;
    case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}

	return(DefWindowProc(hDlg,message,wParam,lParam));
}

// Commands
// 2026: every change of the list links/unlinks under chainLock (the
// playback thread walks the same list), and every list walk is bounded.

// swaps node 'index' with the one after it
static void swapnext(int index)
{
	struct modlisttype **pp = &modlist;
	struct modlisttype *a, *b;

	while (*pp && index-- > 0)
		pp = &(*pp)->next;
	a = *pp;
	if (!a || !a->next)
		return;
	b = a->next;

	chain_lock_ui();
	a->next = b->next;
	b->next = a;
	*pp = b;
	chain_unlock();
}

void movenodeup(void)
{
	if (scrollindex > 0 && scrollindex < scrollcount)
	{
		swapnext(scrollindex - 1);

		scrollindex--;
		if (scrollindex < scrollstart)
			scrollstart--;

		InvalidateRect(mainDialog, NULL, FALSE);
	}
}

void movenodedown(void)
{
	if (scrollindex >= 0 && scrollindex < (scrollcount - 1))
	{
		swapnext(scrollindex);

		scrollindex++;
		if (scrollindex > (scrollstart + 3))
			scrollstart++;

		InvalidateRect(mainDialog, NULL, FALSE);
	}
}

// 2026: WINAPI as CreateThread requires; does not touch the node any more
// after Config returns (the old code wrote into a node that may already
// have been freed).
static DWORD WINAPI configThread(LPVOID param)
{
	struct modlisttype *temp = (struct modlisttype *) param;
	struct hcall c;

	memset(&c, 0, sizeof(c));
	if (temp->dllType == 1)
	{
		c.op = HC_CONFIG1;
		c.fn = (void *) temp->module.v1->Config;
		c.p = temp->module.v1;
	}
	else
	{
		c.op = HC_CONFIG2;
		c.fn = (void *) temp->module.v2->Config;
		c.p = temp->module.v2;
	}
	dbg("%s: Config", temp->dllPath);
	if (hcall_run(&c, temp->dllPath) == 0)
	{
		temp->crashed = 1;
		if (mainDialog)
			PostMessageA(mainDialog, WM_MFX_PLUGINCRASH, 0, 0);
	}

	return 0;
}

void confignode(void)
{
	struct modlisttype *temp = node_at(scrollindex);

	if (!temp)
		return;
	if (temp->crashed || !temp->ready)
	{
		MessageBeep(MB_ICONEXCLAMATION);
		return;
	}

	// a finished config thread is cleaned up here; a running one is left alone
	if (temp->configThreadHandle &&
		WaitForSingleObject(temp->configThreadHandle, 0) == WAIT_OBJECT_0)
	{
		CloseHandle(temp->configThreadHandle);
		temp->configThreadHandle = NULL;
		temp->configThreadId = 0;
	}

	if (!(temp->configThreadHandle))
	{
		temp->configThreadHandle = CreateThread(NULL, 0, configThread,
			temp, 0, &(temp->configThreadId));
	}
}

void removenode(void)
{
	struct modlisttype **pp = &modlist;
	struct modlisttype *temp;
	int counter = scrollindex;

	if (scrollindex < 0 || scrollindex >= scrollcount)
		return;

	while (*pp && counter-- > 0)
		pp = &(*pp)->next;
	temp = *pp;
	if (!temp)
		return;

	chain_lock_ui();
	*pp = temp->next;
	chain_unlock();

	scrollcount--;
	if (!scrollcount)
	{
		scrollindex = -1;
		scrollstart = 0;
	}
	else
	{
		if (scrollindex == scrollcount)
			scrollindex = scrollcount - 1;

		if (scrollindex < scrollstart)
			scrollstart--;
		if (scrollstart > 0 && scrollstart > scrollcount - 4)
			scrollstart = (scrollcount > 4) ? scrollcount - 4 : 0;
	}

	InvalidateRect(mainDialog, NULL, FALSE);

	dbg("removing %s module %d", temp->dllPath, temp->dllModule);
	node_release(temp);
}

void selectnode(void)
{
	struct modlisttype *temp = node_at(scrollindex);

	if (temp && scrollindex < scrollcount)
	{
		chain_lock_ui();
		temp->dllModuleEn = ! temp->dllModuleEn;
		chain_unlock();

		if (temp->dllType == 1 && temp->ready && !temp->crashed)
		{
			struct hcall c;

			node_set_ready(temp, 0);
			memset(&c, 0, sizeof(c));
			c.op = HC_RESTART1;
			c.fn = (void *) temp->module.v1->Restart;
			c.p = temp->module.v1;
			if (hcall_run(&c, temp->dllPath) == 0)
				temp->crashed = 1;
			node_set_ready(temp, 1);
			if (temp->crashed)
				report_crashes();
		}

		InvalidateRect(mainDialog, NULL, FALSE);
	}
}

void reloadnode(void)
{
	struct modlisttype *temp = node_at(scrollindex);
	struct hcall c;

	if (!temp)
		return;
	if (temp->crashed)
	{
		MessageBox(mainDialog, "This plug-in crashed earlier and cannot be reloaded.\n"
			"Remove it from the list and restart the player.", PROGRAMNAME, MB_OK | MB_ICONEXCLAMATION);
		return;
	}

	if (temp->dllType == 1)
	{
		if (!temp->ready)
			return;
		node_set_ready(temp, 0);
		memset(&c, 0, sizeof(c));
		c.op = HC_RESTART1;
		c.fn = (void *) temp->module.v1->Restart;
		c.p = temp->module.v1;
		if (hcall_run(&c, temp->dllPath) == 0)
			temp->crashed = 1;
		node_set_ready(temp, 1);
	}
	else
	{
		struct dsplib L;
		char err[300];
		char desc[256];
		winampDSPModule *m;
		int r;

		dbg("reloading %s module %d", temp->dllPath, temp->dllModule);

		// detach from the playback thread first
		node_set_ready(temp, 0);

		if (!stop_config_thread(temp))
		{
			node_set_ready(temp, 1);
			return;
		}

		if (temp->module.v2)
		{
			memset(&c, 0, sizeof(c));
			c.op = HC_QUIT2;
			c.fn = (void *) temp->module.v2->Quit;
			c.p = temp->module.v2;
			if (hcall_run(&c, temp->dllPath) == 0)
			{
				temp->crashed = 1;
				report_crashes();
				return;
			}
			safe_free(temp->dllInst, temp->dllPath);
		}
		temp->dllInst = NULL;
		temp->module.v2 = NULL;

		if (!lib_open(&L, temp->dllPath, err, sizeof(err)))
		{
			MessageBox(mainDialog, err, PROGRAMNAME, MB_OK | MB_ICONSTOP);
			InvalidateRect(mainDialog, NULL, FALSE);
			return;		// node stays in the list, switched off
		}
		m = (L.type == 2) ? (winampDSPModule *) lib_module(&L, temp->dllModule, desc, sizeof(desc)) : NULL;
		r = -1;
		if (m)
		{
			module_prepare(2, m, L.inst);
			memset(&c, 0, sizeof(c));
			c.op = HC_INIT2;
			c.fn = (void *) m->Init;
			c.p = m;
			r = hcall_run(&c, temp->dllPath);
			dbg("%s: Init after reload -> %d/%d", temp->dllPath, r, (int) c.ret);
		}
		if (r == 0)
			L.crashed = 1;
		if (!m || r <= 0 || c.ret != 0)
		{
			lib_close(&L);
			MessageBox(mainDialog, "Error loading module.", PROGRAMNAME, MB_OK | MB_ICONSTOP);
			InvalidateRect(mainDialog, NULL, FALSE);
			return;
		}

		temp->dllInst = L.inst;
		temp->module.v2 = m;
		scopy(temp->description, desc, sizeof(temp->description));
		node_set_ready(temp, 1);
	}
	InvalidateRect(mainDialog, NULL, FALSE);
}

void loadlist(void)
{
	OPENFILENAME ofn;
	char szFile[MAX_PATH];

	strcpy(szFile, "*.mfx");

	memset(&ofn, 0, sizeof(ofn));		// 2026: unused fields were garbage
	ofn.lStructSize			= sizeof(OPENFILENAME);
	ofn.hwndOwner			= mainDialog;
	ofn.lpstrFilter			= "MuchFX\xb2 settings (*.mfx)\0*.mfx\0\0";
	ofn.lpstrCustomFilter	= NULL;
	ofn.nFilterIndex		= 1;
	ofn.lpstrFile			= szFile;
	ofn.nMaxFile			= sizeof(szFile);
	ofn.lpstrFileTitle		= NULL;
	ofn.nMaxFileTitle		= 0;
	ofn.lpstrInitialDir		= inidir;
	ofn.lpstrTitle			= NULL;
	ofn.Flags				= OFN_EXPLORER |
							  OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
							  OFN_HIDEREADONLY;
	ofn.nFileOffset			= 0;
	ofn.nFileExtension		= 0;
	ofn.lpstrDefExt			= "MFX";

	if (GetOpenFileName(&ofn))
	{
		char *list = (char *) malloc(16384);
		char *fail = (char *) malloc(4096);

		if (!list || !fail)
		{
			free(list);
			free(fail);
			return;
		}
		*fail = '\0';

		dbg("loading list %s", szFile);

		// Clear list
		clear_chain();
		InvalidateRect(mainDialog, NULL, FALSE);

		GetPrivateProfileString("MuchFX", "Plugins", "", list, 16384, szFile);
		load_plugin_list(list, fail, 4096);

		if (*fail)
		{
			char *msg = (char *) malloc(4200);

			if (msg)
			{
				sfmt(msg, 4200, "These plug-ins were skipped:\n\n%s", fail);
				MessageBox(mainDialog, msg, PROGRAMNAME, MB_OK | MB_ICONEXCLAMATION);
				free(msg);
			}
		}
		free(list);
		free(fail);
		InvalidateRect(mainDialog, NULL, FALSE);
	}
}

void savelist(void)
{
	OPENFILENAME ofn;
	char szFile[MAX_PATH];

	strcpy(szFile, "*.mfx");

	memset(&ofn, 0, sizeof(ofn));		// 2026: unused fields were garbage
	ofn.lStructSize			= sizeof(OPENFILENAME);
	ofn.hwndOwner			= mainDialog;
	ofn.lpstrFilter			= "MuchFX\xb2 settings (*.mfx)\0*.mfx\0\0";
	ofn.lpstrCustomFilter	= NULL;
	ofn.nFilterIndex		= 1;
	ofn.lpstrFile			= szFile;
	ofn.nMaxFile			= sizeof(szFile);
	ofn.lpstrFileTitle		= NULL;
	ofn.nMaxFileTitle		= 0;
	ofn.lpstrInitialDir		= inidir;
	ofn.lpstrTitle			= NULL;
	// 2026: OFN_FILEMUSTEXIST made it impossible to save to a new file
	ofn.Flags				= OFN_EXPLORER | OFN_PATHMUSTEXIST |
							  OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT;
	ofn.nFileOffset			= 0;
	ofn.nFileExtension		= 0;
	ofn.lpstrDefExt			= "MFX";

	if (GetSaveFileName(&ofn))
	{
		char *list = build_plugin_list();

		// Save settings
		if (list)
		{
			if (!WritePrivateProfileString("MuchFX", "Plugins", list, szFile))
				MessageBox(mainDialog, "Could not write the settings file.",
					PROGRAMNAME, MB_OK | MB_ICONSTOP);
			free(list);
		}
	}
}

// ---------------------------------------------------------------------
// Add Plug-in dialog
// 2026: rewritten.  The old code LoadLibrary()'d every dsp_*.dll in the
// Plugins folder - itself included - and called winampDSPGetHeader2()
// without the HWND argument, which crashed dsp_sps.dll at once (Winamp
// dump) and, by FreeLibrary()ing itself, unloaded this DLL under its own
// dialog (WACUP dump).  Now the list is built from file names (plus
// descriptions remembered in the cache), and a plug-in is loaded only when
// the user selects it, with Winamp's HWND, guarded.  Item data holds the
// file name, so long descriptions no longer overflow fixed buffers.
// ---------------------------------------------------------------------

static struct {
	struct dsplib lib;		// selected library, lib.inst == NULL if none
	int module;				// selected module index, -1 = none
} add;

static void add_close_lib(void)
{
	lib_close(&add.lib);
	add.module = -1;
}

static void add_fill_list(HWND hDlg)
{
	WIN32_FIND_DATAA fd;
	HANDLE hFind;
	char pattern[MAX_PATH + 16];
	char text[MAX_PATH + 300];

	SendDlgItemMessage(hDlg, IDC_LIST, LB_RESETCONTENT, 0, 0);

	sfmt(pattern, sizeof(pattern), "%s\\dsp_*.dll", plugindir);
	hFind = FindFirstFileA(pattern, &fd);
	if (hFind == INVALID_HANDLE_VALUE)
		return;
	do
	{
		const char *desc;
		char *name;
		LRESULT idx;

		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		if (is_excluded(fd.cFileName) || !valid_file_name(fd.cFileName))
		{
			dbg("add list: skipping %s", fd.cFileName);
			continue;
		}

		desc = findcache(fd.cFileName);
		if (desc)
			sfmt(text, sizeof(text), "%s (%s)", desc, fd.cFileName);
		else
			sfmt(text, sizeof(text), "%s", fd.cFileName);

		name = _strdup(fd.cFileName);
		if (!name)
			break;
		idx = SendDlgItemMessage(hDlg, IDC_LIST, LB_ADDSTRING, 0, (LPARAM) text);
		if (idx < 0)
		{
			free(name);
			break;
		}
		SendDlgItemMessage(hDlg, IDC_LIST, LB_SETITEMDATA, (WPARAM) idx, (LPARAM) name);
	} while (FindNextFileA(hFind, &fd));
	FindClose(hFind);
}

static const char *add_item_file(HWND hDlg, LRESULT idx)
{
	LRESULT d;

	if (idx < 0)
		return NULL;
	d = SendDlgItemMessage(hDlg, IDC_LIST, LB_GETITEMDATA, (WPARAM) idx, 0);
	if (d == LB_ERR || d == 0)
		return NULL;
	return (const char *) d;
}

// loads the selected library and lists its modules
static void add_select(HWND hDlg)
{
	LRESULT idx = SendDlgItemMessage(hDlg, IDC_LIST, LB_GETCURSEL, 0, 0);
	const char *file = add_item_file(hDlg, idx);
	char err[300];
	char desc[256];
	char text[MAX_PATH + 300];
	int i;

	add_close_lib();
	SendDlgItemMessage(hDlg, IDC_MODULE, CB_RESETCONTENT, 0, 0);
	if (!file)
		return;

	if (!lib_open(&add.lib, file, err, sizeof(err)))
	{
		sfmt(text, sizeof(text), "%s:\n%s", file, err);
		MessageBox(hDlg, text, PROGRAMNAME, MB_OK | MB_ICONEXCLAMATION);
		return;
	}

	// remember the description, and show it in the list from now on
	if (!findcache(file))
	{
		char *name = (char *) file;		// our own heap copy (item data)

		addcache(file, add.lib.desc, TRUE);
		sfmt(text, sizeof(text), "%s (%s)", findcache(file) ? findcache(file) : add.lib.desc, file);
		SendDlgItemMessage(hDlg, IDC_LIST, LB_DELETESTRING, (WPARAM) idx, 0);
		idx = SendDlgItemMessage(hDlg, IDC_LIST, LB_ADDSTRING, 0, (LPARAM) text);
		if (idx >= 0)
		{
			SendDlgItemMessage(hDlg, IDC_LIST, LB_SETITEMDATA, (WPARAM) idx, (LPARAM) name);
			SendDlgItemMessage(hDlg, IDC_LIST, LB_SETCURSEL, (WPARAM) idx, 0);
		}
		else
			free(name);
	}

	for (i = 0; i < MAX_MODULES_PER_LIB; i++)
	{
		if (!lib_module(&add.lib, i, desc, sizeof(desc)))
			break;
		SendDlgItemMessage(hDlg, IDC_MODULE, CB_ADDSTRING, 0, (LPARAM) desc);
	}

	if (add.lib.crashed)
	{
		add_close_lib();
		SendDlgItemMessage(hDlg, IDC_MODULE, CB_RESETCONTENT, 0, 0);
		sfmt(text, sizeof(text), "%s crashed and was not loaded.", add.lib.file);
		MessageBox(hDlg, text, PROGRAMNAME, MB_OK | MB_ICONSTOP);
		return;
	}
	if (i == 0)
	{
		add_close_lib();
		sfmt(text, sizeof(text), "%s:\nthe plug-in offers no usable module.", add.lib.file);
		MessageBox(hDlg, text, PROGRAMNAME, MB_OK | MB_ICONEXCLAMATION);
		return;
	}

	SendDlgItemMessage(hDlg, IDC_MODULE, CB_SETCURSEL, 0, 0);
	add.module = 0;
}

//
//  FUNCTION: GetAdd(HWND, UINT, WPARAM, LPARAM)
//
//  MESSAGES:
//
//	WM_INITDIALOG - intializes the page
//	WM_COMMAND - saves the id of the choice selected
//
INT_PTR CALLBACK GetAdd(
	HWND hDlg,
	UINT message,
	WPARAM wParam,
	LPARAM lParam)
{
	(void) lParam;

	switch (message) {
	case WM_INITDIALOG:
		memset(&add, 0, sizeof(add));
		add.module = -1;
		add_fill_list(hDlg);
		// nothing is loaded until the user picks a plug-in
		SendDlgItemMessage(hDlg, IDC_LIST, LB_SETCURSEL, (WPARAM) -1, 0);
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case IDC_LIST:
			if (HIWORD(wParam) == LBN_SELCHANGE)
				add_select(hDlg);
			else if (HIWORD(wParam) == LBN_DBLCLK)
				PostMessage(hDlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
			else
				return FALSE;
			break;

		case IDC_MODULE:
			if (HIWORD(wParam) != CBN_SELCHANGE)
				return FALSE;
			add.module = (int) SendDlgItemMessage(hDlg, IDC_MODULE, CB_GETCURSEL, 0, 0);
			break;

		case IDC_CONFIG:
			if (HIWORD(wParam) != BN_CLICKED)
				return FALSE;
			if (add.lib.inst && add.module >= 0)
			{
				void *m = lib_module(&add.lib, add.module, NULL, 0);
				struct hcall c;

				if (!m)
					break;
				module_prepare(add.lib.type, m, add.lib.inst);
				memset(&c, 0, sizeof(c));
				c.op = (add.lib.type == 2) ? HC_CONFIG2 : HC_CONFIG1;
				c.fn = (add.lib.type == 2) ? (void *) ((winampDSPModule *) m)->Config
					: (void *) ((winampDSPModule1 *) m)->Config;
				c.p = m;
				if (hcall_run(&c, add.lib.file) == 0)
				{
					add.lib.crashed = 1;
					add_close_lib();
					SendDlgItemMessage(hDlg, IDC_MODULE, CB_RESETCONTENT, 0, 0);
					MessageBox(hDlg, "The plug-in crashed in its configuration.",
						PROGRAMNAME, MB_OK | MB_ICONSTOP);
				}
			}
			break;

		case IDOK:
			if (HIWORD(wParam) != BN_CLICKED)
				return FALSE;
			if (add.lib.inst && add.module >= 0)
			{
				char err[300];
				int why;
				struct modlisttype *n = node_create(&add.lib, add.module, TRUE,
					err, sizeof(err), &why);

				if (n)
				{
					node_append(n);
					EndDialog(hDlg, TRUE);
				}
				else if (why == NC_DUP)
					MessageBox(hDlg,"Can't load two instances of a plug-in.",
						PROGRAMNAME,MB_OK | MB_ICONEXCLAMATION);
				else
				{
					char text[400];

					sfmt(text, sizeof(text), "Error loading module:\n%s", err);
					dbg("%s: %s", add.lib.file, err);
					add_close_lib();
					MessageBox(hDlg, text, PROGRAMNAME, MB_OK | MB_ICONSTOP);
					EndDialog(hDlg, TRUE);
				}
			}
			else
			{
				add_close_lib();
				EndDialog(hDlg, TRUE);
			}
			break;

		case IDCANCEL:
			add_close_lib();
			EndDialog(hDlg, TRUE);
			break;

		default:
			return FALSE;
		}
		break;

	case WM_CLOSE:
		add_close_lib();
		EndDialog(hDlg, TRUE);
		break;

	case WM_DESTROY:
		{
			LRESULT i, n = SendDlgItemMessage(hDlg, IDC_LIST, LB_GETCOUNT, 0, 0);

			for (i = 0; i < n; i++)
				free((void *) add_item_file(hDlg, i));
			SendDlgItemMessage(hDlg, IDC_LIST, LB_RESETCONTENT, 0, 0);
			add_close_lib();
		}
		return FALSE;

	default:
		return FALSE;
	}
	return TRUE;
}
//
//  FUNCTION: GetAbout(HWND, UINT, UINT, LONG)
//
//  MESSAGES:
//	
//	WM_INITDIALOG - intializes the page
//	WM_NOTIFY - processes the notifications sent to the page
//	WM_COMMAND - saves the id of the choice selected
//
INT_PTR CALLBACK GetAbout(
	HWND hDlg,
	UINT message,
	WPARAM wParam,
	LPARAM lParam)
{
	(void) lParam;

	switch (message)
	{
		case WM_INITDIALOG:
			break;		

		case WM_COMMAND:
			if (HIWORD(wParam) == BN_CLICKED)
			{
				switch(LOWORD(wParam)) {
				case IDCANCEL:
					EndDialog(hDlg, TRUE);										
					break;				
				default:
					return FALSE;
				}
			}
			else
				return FALSE;

			break;
		case WM_CLOSE:
			EndDialog(hDlg, TRUE);
			break;
		default:
			return FALSE;
	}
	return TRUE;   
}
