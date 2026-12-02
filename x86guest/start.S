/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 Gabriel Perez */
/* LC_UNIXTHREAD entry: rsp -> argc, argv[], 0, envp[], 0, apple[] */
	.text
	.globl _start
_start:
	movq	(%rsp), %rdi
	leaq	8(%rsp), %rsi
	leaq	16(%rsp,%rdi,8), %rdx
	andq	$-16, %rsp
	callq	_main
	movl	%eax, %edi
	movl	$0x2000001, %eax	/* exit */
	syscall
	hlt

/* libsyscall-style stubs: arguments 7+ stay on the stack for the kernel */
	.globl _mach_msg2_trap
_mach_msg2_trap:
	movq	%rcx, %r10
	movl	$0x100002f, %eax
	syscall
	retq
