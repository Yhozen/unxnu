// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// arch(1) for XNU/wasm: run a universal Mach-O as one of its slices, through
// posix_spawn(2)'s CPU preference (POSIX_SPAWN_SETEXEC, as macOS's arch does).
//   arch                      print this process's architecture
//   arch -x86_64|-arm64 prog [args...]
// The attribute layout mirrors struct _posix_spawnattr in XNU's
// bsd/sys/spawn_internal.h (xnu-12377, APSL-2.0); the kernel copies in attr_size bytes.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>

#define CPU_TYPE_X86_64 0x01000007
#define CPU_TYPE_ARM64  0x0100000c
#define POSIX_SPAWN_SETEXEC 0x0040
#define SYS_posix_spawn 244

struct spawnattr {
	short psa_flags, flags_padding;
	uint32_t psa_sigdefault, psa_sigmask;
	int psa_pgroup;
	int psa_binprefs[4];
	int psa_pcontrol, psa_apptype;
	uint64_t psa_cpumonitor_percent, psa_cpumonitor_interval, psa_reserved;
	short psa_jetsam_flags, short_padding;
	int psa_priority, psa_memlimit_active, psa_memlimit_inactive;
	uint64_t psa_qos_clamp;
	int psa_darwin_role, psa_thread_limit;
	uint64_t psa_max_addr;
	bool psa_no_smt, psa_4k, psa_tecs;
	int psa_platform;
	int psa_subcpuprefs[4];
	uint32_t psa_options, psa_port_soft_limit, psa_port_hard_limit;
	uint32_t psa_filedesc_soft_limit, psa_filedesc_hard_limit, psa_crash_behavior;
	int psa_dataless_iopolicy;
	uint64_t psa_crash_behavior_deadline;
	uint8_t psa_launch_type;
	uint16_t psa_sec_flags;
	uint32_t psa_crash_count, psa_throttle_timeout;
	uint32_t psa_kqworkloop_soft_limit, psa_kqworkloop_hard_limit;
	uint32_t psa_conclave_mem_limit;
	void *psa_ports, *psa_mac_extensions, *psa_coalition_info, *psa_persona_info;
	void *psa_posix_cred_info;
	char *psa_subsystem_root_path, *psa_conclave_id;
};

struct spawn_args_desc {
	size_t attr_size; struct spawnattr *attrp;
	size_t file_actions_size; void *file_actions;
	size_t port_actions_size; void *port_actions;
	size_t mac_extensions_size; void *mac_extensions;
	size_t coal_info_size; void *coal_info;
	size_t persona_info_size; void *persona_info;
	size_t posix_cred_info_size; void *posix_cred_info;
	size_t subsystem_root_path_size; char *subsystem_root_path;
	size_t conclave_id_size; char *conclave_id;
};

extern char **environ;

static long spawn(int *pid, const char *path, struct spawn_args_desc *ad, char **argv, char **envp)
{
#if defined(__x86_64__)
	long ret; register long r10 __asm__("r10") = (long)argv; register long r8 __asm__("r8") = (long)envp;
	__asm__ volatile ("syscall\n\tjnc 1f\n\tneg %%rax\n1:" : "=a"(ret), "+r"(r10), "+r"(r8)
	    : "a"(0x2000000L | SYS_posix_spawn), "D"(pid), "S"(path), "d"(ad) : "rcx", "r11", "memory", "cc");
	return ret;
#else
	register long x16 __asm__("x16") = SYS_posix_spawn;
	register long x0 __asm__("x0") = (long)pid, x1 __asm__("x1") = (long)path, x2 __asm__("x2") = (long)ad;
	register long x3 __asm__("x3") = (long)argv, x4 __asm__("x4") = (long)envp;
	__asm__ volatile ("svc #0x80\n\tb.cc 1f\n\tneg x0, x0\n1:" : "+r"(x0), "+r"(x1) : "r"(x16), "r"(x2), "r"(x3), "r"(x4) : "memory", "cc");
	return x0;
#endif
}

int main(int argc, char **argv)
{
	if (argc < 2) {
#if defined(__x86_64__)
		puts("x86_64");
#else
		puts("arm64");
#endif
		return 0;
	}
	int cpu;
	if (!strcmp(argv[1], "-x86_64")) cpu = CPU_TYPE_X86_64;
	else if (!strcmp(argv[1], "-arm64")) cpu = CPU_TYPE_ARM64;
	else { fprintf(stderr, "usage: arch [-x86_64|-arm64 program [args...]]\n"); return 1; }
	if (argc < 3) { fprintf(stderr, "arch: no program\n"); return 1; }
	char path[1024];
	const char *prog = argv[2];
	if (!strchr(prog, '/')) {         /* a PATH lookup, like execvp */
		const char *p = getenv("PATH"); if (!p) p = "/usr/bin:/bin";
		for (const char *s = p; ; ) {
			const char *e = strchr(s, ':'); size_t n = e ? (size_t)(e - s) : strlen(s);
			snprintf(path, sizeof path, "%.*s/%s", (int)n, s, prog);
			if (!access(path, X_OK)) { prog = path; break; }
			if (!e) break;
			s = e + 1;
		}
	}
	struct spawnattr a; memset(&a, 0, sizeof a);
	a.psa_flags = POSIX_SPAWN_SETEXEC;
	a.psa_binprefs[0] = cpu;
	a.psa_subcpuprefs[0] = -1;     /* CPU_SUBTYPE_ANY, as posix_spawnattr_setbinpref_np sets */
	a.psa_pgroup = 0;
	struct spawn_args_desc ad; memset(&ad, 0, sizeof ad);
	ad.attr_size = sizeof a; ad.attrp = &a;
	int pid = 0;
	long r = spawn(&pid, prog, &ad, argv + 2, environ);
	/* a SETEXEC spawn that fails on the CPU preference comes back with 0 here (seen on this kernel) */
	fprintf(stderr, "arch: posix_spawn: %s: %s\n", prog, r ? strerror((int)-r) : "Bad CPU type in executable");
	return 1;
}
