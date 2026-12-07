/*
 * guard.c - structured-exception guard for calls into hosted plug-ins.
 * Part of muchfx 0.9903 (2026 fix); see guard.h and dsp_muchfx.txt.
 *
 * x86 (32-bit) only.  The SEH frame is built by hand because GCC has no
 * __try/__except on i686-w64-mingw32:
 *
 *   mfx_guarded_call: pushes an EXCEPTION_REGISTRATION record
 *       { previous, handler, excode pointer } on its own stack, links it
 *       into fs:[0], calls fn(ctx), unlinks it.
 *   mfx_seh_handler: for a caught exception code, RtlUnwind()s every SEH
 *       frame the plug-in registered above ours (this runs the plug-in's
 *       own __finally/destructor handlers and leaves fs:[0] pointing at our
 *       record), then sets ESP back to our record and jumps to the resume
 *       label, which unlinks the record and returns 0.  This is the same
 *       sequence MSVC's _except_handler3 uses to enter an __except block.
 *
 * The DLL has no SafeSEH table and is not marked NO_SEH, so Windows accepts
 * a handler that lies inside the image (checked with objdump at build time).
 */
#include "guard.h"

/* Exception codes we catch.  Debugger events (breakpoint, single step) and
   anything unknown are passed on; a stack overflow is passed on as well,
   because after it the thread has no guard page and resuming is unsafe. */
int __cdecl mfx_seh_filter(DWORD code)
{
	switch (code) {
	case EXCEPTION_ACCESS_VIOLATION:
	case EXCEPTION_ILLEGAL_INSTRUCTION:
	case EXCEPTION_PRIV_INSTRUCTION:
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
	case EXCEPTION_INT_OVERFLOW:
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
	case EXCEPTION_DATATYPE_MISALIGNMENT:
	case EXCEPTION_IN_PAGE_ERROR:
	case EXCEPTION_FLT_DIVIDE_BY_ZERO:
	case EXCEPTION_FLT_INVALID_OPERATION:
	case EXCEPTION_FLT_OVERFLOW:
	case EXCEPTION_FLT_STACK_CHECK:
	case EXCEPTION_FLT_UNDERFLOW:
	case EXCEPTION_FLT_INEXACT_RESULT:
	case EXCEPTION_FLT_DENORMAL_OPERAND:
	case 0xE06D7363:	/* uncaught MSVC C++ exception thrown by the plug-in */
		return 1;
	default:
		return 0;
	}
}

/*
 * Frame layout (ESP after the three pushes = record address = EBP-24):
 *   [rec+0]  previous fs:[0]
 *   [rec+4]  handler (mfx_seh_handler)
 *   [rec+8]  DWORD *excode
 * Above it: saved EDI, ESI, EBX, EBP, return address, fn, ctx, excode.
 * ESP is recomputed from EBP after the call, so a callee that is really
 * __stdcall (pops its own argument) cannot misalign the frame.
 */
__asm__ (
	"	.text\n"
	"	.globl	_mfx_guarded_call\n"
	"	.def	_mfx_guarded_call; .scl 2; .type 32; .endef\n"
	"_mfx_guarded_call:\n"
	"	pushl	%ebp\n"
	"	movl	%esp, %ebp\n"
	"	pushl	%ebx\n"
	"	pushl	%esi\n"
	"	pushl	%edi\n"
	"	pushl	16(%ebp)\n"			/* rec+8: excode pointer */
	"	pushl	$_mfx_seh_handler\n"	/* rec+4: handler */
	"	pushl	%fs:0\n"				/* rec+0: previous record */
	"	movl	%esp, %fs:0\n"
	"	pushl	12(%ebp)\n"				/* ctx */
	"	call	*8(%ebp)\n"				/* fn(ctx) */
	"	leal	-24(%ebp), %esp\n"		/* back to the record */
	"	movl	$1, %eax\n"
	"	jmp	1f\n"
	"_mfx_seh_resume:\n"				/* entered with ESP = record */
	"	xorl	%eax, %eax\n"
	"1:\n"
	"	movl	(%esp), %ecx\n"
	"	movl	%ecx, %fs:0\n"			/* unlink */
	"	addl	$12, %esp\n"
	"	popl	%edi\n"
	"	popl	%esi\n"
	"	popl	%ebx\n"
	"	popl	%ebp\n"
	"	ret\n"
	"\n"
	/* EXCEPTION_DISPOSITION handler(EXCEPTION_RECORD *rec, void *frame,
	                                 CONTEXT *ctx, void *dispatcher)   */
	"	.def	_mfx_seh_handler; .scl 3; .type 32; .endef\n"
	"_mfx_seh_handler:\n"
	"	movl	4(%esp), %eax\n"		/* rec */
	"	testl	$6, 4(%eax)\n"			/* EXCEPTION_UNWINDING|EXCEPTION_EXIT_UNWIND */
	"	jnz	9f\n"
	"	pushl	(%eax)\n"				/* rec->ExceptionCode */
	"	call	_mfx_seh_filter\n"
	"	addl	$4, %esp\n"
	"	testl	%eax, %eax\n"
	"	jz	9f\n"
	"	movl	4(%esp), %eax\n"		/* rec */
	"	movl	8(%esp), %edx\n"		/* our record */
	"	movl	8(%edx), %ecx\n"		/* excode pointer */
	"	testl	%ecx, %ecx\n"
	"	jz	2f\n"
	"	movl	(%eax), %eax\n"
	"	movl	%eax, (%ecx)\n"
	"2:\n"
	"	movl	4(%esp), %eax\n"
	"	movl	8(%esp), %edx\n"
	"	pushl	$0\n"					/* ReturnValue */
	"	pushl	%eax\n"					/* ExceptionRecord */
	"	pushl	$3f\n"					/* TargetIp */
	"	pushl	%edx\n"					/* TargetFrame = our record */
	"	call	_RtlUnwind@16\n"		/* returns here, args popped */
	"3:\n"
	"	movl	8(%esp), %esp\n"		/* ESP = our record */
	"	cld\n"
	"	fnclex\n"
	"	jmp	_mfx_seh_resume\n"
	"9:\n"
	"	movl	$1, %eax\n"				/* ExceptionContinueSearch */
	"	ret\n"
);

/* ---- pointer checks (best effort; they cannot prove a pointer is valid,
        only catch NULL, small integers and unmapped/unreadable memory) ---- */

int mfx_ptr_ok(const void *p, UINT_PTR size)
{
	if ((UINT_PTR) p < 0x10000)
		return 0;
	return !IsBadReadPtr(p, size);
}

int mfx_str_ok(const char *s)
{
	if ((UINT_PTR) s < 0x10000)
		return 0;
	return !IsBadStringPtrA(s, 4096);
}

int mfx_code_ok(const void *f)
{
	MEMORY_BASIC_INFORMATION mbi;

	if ((UINT_PTR) f < 0x10000)
		return 0;
	if (!VirtualQuery(f, &mbi, sizeof(mbi)))
		return 0;
	if (mbi.State != MEM_COMMIT)
		return 0;
	/* must be executable memory (DEP would fault on anything else) */
	return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
		PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0 &&
		!(mbi.Protect & PAGE_GUARD);
}
