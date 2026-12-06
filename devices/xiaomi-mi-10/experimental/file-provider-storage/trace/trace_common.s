/* Common body of the GOT thunks (x9 = table index). Arguments, the indirect result register and the
 * stack are passed to the real function untouched; the caller's return address lives in a per-thread
 * side stack (umi_trace_enter/leave), so stack-passed and variadic arguments still line up. */
	.text
	.p2align 2
	.globl _umi_thunk_common
_umi_thunk_common:
	sub	sp, sp, #0x100
	stp	x0, x1, [sp, #0x00]
	stp	x2, x3, [sp, #0x10]
	stp	x4, x5, [sp, #0x20]
	stp	x6, x7, [sp, #0x30]
	stp	x29, x30, [sp, #0x40]
	stp	x8, x9, [sp, #0x50]
	stp	q0, q1, [sp, #0x60]
	stp	q2, q3, [sp, #0x80]
	stp	q4, q5, [sp, #0xa0]
	stp	q6, q7, [sp, #0xc0]
	add	x29, sp, #0x40
	mov	x0, x9
	mov	x1, x30
	ldp	x2, x3, [sp, #0x00]
	bl	_umi_trace_enter
	mov	x16, x0
	ldp	q6, q7, [sp, #0xc0]
	ldp	q4, q5, [sp, #0xa0]
	ldp	q2, q3, [sp, #0x80]
	ldp	q0, q1, [sp, #0x60]
	ldp	x8, x9, [sp, #0x50]
	ldp	x29, x30, [sp, #0x40]
	ldp	x6, x7, [sp, #0x30]
	ldp	x4, x5, [sp, #0x20]
	ldp	x2, x3, [sp, #0x10]
	ldp	x0, x1, [sp, #0x00]
	add	sp, sp, #0x100
	blr	x16
	sub	sp, sp, #0x40
	stp	x0, x1, [sp, #0x00]
	stp	q0, q1, [sp, #0x10]
	stp	x29, x30, [sp, #0x30]
	add	x29, sp, #0x30
	bl	_umi_trace_leave
	mov	x30, x0
	ldp	q0, q1, [sp, #0x10]
	ldp	x0, x1, [sp, #0x00]
	ldr	x29, [sp, #0x30]
	add	sp, sp, #0x40
	ret

/* Replacements for libsystem_kernel's cerror / cerror_nocancel (entered by a branch from the syscall
 * stubs: x0 = errno, x16 = syscall number, x1.. = the call's other arguments, x29 = the stub's frame). */
	.globl _umi_cerror_entry
_umi_cerror_entry:
	mov	x4, #1
	b	1f
	.globl _umi_cerror_nocancel_entry
_umi_cerror_nocancel_entry:
	mov	x4, #0
1:
	stp	x29, x30, [sp, #-0x10]!
	mov	x5, x29
	mov	x29, sp
	mov	x3, x2
	mov	x2, x1
	mov	x1, x16
	ldr	x6, [sp, #8]
	ldr	x7, [sp]
	bl	_umi_cerror_c
	mov	x0, #-1
	mov	x1, #-1
	ldp	x29, x30, [sp], #0x10
	ret
