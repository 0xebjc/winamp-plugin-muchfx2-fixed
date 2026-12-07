/*
 * guard.h - minimal structured-exception guard for calls into hosted
 *           plug-ins (muchfx 0.9903, 2026 fix).
 *
 * GCC for 32-bit Windows has no __try/__except.  guard.c installs a real
 * Win32 SEH registration record (fs:[0]) around one call, and if that call
 * raises an access violation (or a similar hardware fault) it unwinds the
 * plug-in's own SEH frames with RtlUnwind and resumes after the call, the
 * same way MSVC's __except does on x86.
 *
 * What this can NOT do: repair the state the faulting plug-in leaves behind
 * (locks it held, half-written buffers, heap damage).  The caller must treat
 * the plug-in as dead afterwards: never call into it again and never unload
 * it.  Faults in other threads the plug-in created are not caught.
 */
#ifndef MUCHFX_GUARD_H
#define MUCHFX_GUARD_H

#include <windows.h>

/* The guarded function: cdecl, one context pointer. */
typedef void (__cdecl *mfx_guard_fn)(void *ctx);

/*
 * Calls fn(ctx) inside an SEH frame.
 * Returns 1 when fn returned normally, 0 when an exception was caught;
 * in that case *excode (if not NULL) receives the exception code.
 */
int __cdecl mfx_guarded_call(mfx_guard_fn fn, void *ctx, DWORD *excode);

/* Pointer sanity checks used before calling into or reading from a plug-in. */
int mfx_ptr_ok(const void *p, UINT_PTR size);
int mfx_str_ok(const char *s);
int mfx_code_ok(const void *f);

#endif
