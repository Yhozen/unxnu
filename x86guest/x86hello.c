/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 Gabriel Perez */
/* An x86-64 Mach-O for XNU: no libc, no dyld, raw Darwin syscalls and Mach traps. */
#include "dsys.h"
extern i64 mach_msg2_trap(void *, u64, u64, u64, u64, u64, u64, u64);

static int sysctl2(int a, int b, char *buf, u64 len) {
	int mib[2] = { a, b }; u64 l = len;
	i64 r = sys6(SYS_UNIX(202), mib, 2, buf, &l, 0, 0);
	if (r < 0) return (int)r;
	return (int)l;
}
static void line(const char *k, const char *v) { puts_("  "); puts_(k); puts_(v); puts_("\n"); }

static void cpuid(u32 leaf, u32 r[4]) { __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "0"(leaf), "2"(0)); }

int main(int argc, char **argv, char **envp) {
	char buf[256];
	(void)envp;
	puts_("\033[1;36mHello from an x86-64 Mach-O, running on XNU in WebAssembly\033[0m\n");
	u32 r[4]; char vendor[13];
	cpuid(0, r); memcpy(vendor, &r[1], 4); memcpy(vendor + 4, &r[3], 4); memcpy(vendor + 8, &r[2], 4); vendor[12] = 0;
	line("cpuid vendor:   ", vendor);
	{ char brand[49]; for (int i = 0; i < 3; i++) { cpuid(0x80000002 + i, r); memcpy(brand + 16 * i, r, 16); } brand[48] = 0;
	  line("cpuid brand:    ", brand); }
	if (sysctl2(1, 1, buf, sizeof buf) > 0) line("kern.ostype:    ", buf);
	if (sysctl2(1, 2, buf, sizeof buf) > 0) line("kern.osrelease: ", buf);
	if (sysctl2(1, 4, buf, sizeof buf) > 0) line("kern.version:   ", buf);
	if (sysctl2(6, 1, buf, sizeof buf) > 0) line("hw.machine:     ", buf);
	{ int ct = 0; u64 l = sizeof ct; const char *n = "sysctl.proc_cputype";
	  if (sys6(SYS_UNIX(274), n, slen(n), &ct, &l, 0, 0) >= 0) { puts_("  sysctl.proc_cputype: "); putx((u32)ct); puts_(ct == 0x01000007 ? " (CPU_TYPE_X86_64)\n" : "\n"); } }
	puts_("  pid "); putu(sys0(SYS_UNIX(20))); puts_(", ppid "); putu(sys0(SYS_UNIX(39))); puts_(", argc "); putu(argc); puts_(", argv[0] "); puts_(argv[0]); puts_("\n");
	/* Mach: our task port, pid_for_task, and a message to ourselves through a new port */
	u32 task = (u32)sys0(SYS_MACH(28)), port = 0; i32 tpid = -1;
	sys3(SYS_MACH(46), task, &tpid, 0);
	sys3(SYS_MACH(16), task, 1 /* MACH_PORT_RIGHT_RECEIVE */, &port);
	sys4(SYS_MACH(21), task, port, port, 20 /* MACH_MSG_TYPE_MAKE_SEND */);
	i64 kr;
	puts_("  mach_task_self() = "); putx(task); puts_(" (pid_for_task: "); putu((u64)tpid); puts_("), new port "); putx(port); puts_("\n");
	struct { u32 bits, size, remote, local, voucher; i32 id; u64 payload; u64 trailer[8]; } msg;
	memset(&msg, 0, sizeof msg);
	msg.payload = 0x5844584e2d363878ULL;
#define MACH64_SEND_MQ_CALL 0x0000000400000000ull
#define MACH64_SEND_KOBJECT_CALL 0x0000000200000000ull
	/* mach_msg2(data, options, bits|size<<32, remote|local<<32, voucher|id<<32, desc|rcv_name<<32, rcv_size|prio<<32, timeout) */
	kr = mach_msg2_trap(&msg, 1 | 2 | MACH64_SEND_MQ_CALL, 19 | (32ull << 32), port, (u64)0x86 << 32,
	    (u64)port << 32, sizeof msg, 0);
	puts_("  mach_msg2 send+receive to self: kr="); putu((u64)kr); puts_(", msgh_id="); putx((u32)msg.id);
	puts_(", payload intact: "); puts_(msg.payload == 0x5844584e2d363878ULL ? "yes\n" : "NO\n");
	/* host_info(HOST_BASIC_INFO) as a MIG call to the host port (subsystem 200) */
	{
		u32 host = (u32)sys0(SYS_MACH(29)), reply = (u32)sys0(SYS_MACH(26));
		struct { u32 bits, size, remote, local, voucher; i32 id; u64 ndr; i32 flavor; u32 cnt; } rq;
		struct { u32 bits, size, remote, local, voucher; i32 id; u64 ndr; i32 ret; u32 cnt;
			 i32 max_cpus, avail_cpus; u32 memory_size; i32 cpu_type, cpu_subtype, cpu_threadtype, physical_cpu, physical_cpu_max, logical_cpu, logical_cpu_max; u64 max_mem; u64 trailer[8]; } rp;
		memset(&rq, 0, sizeof rq); memset(&rp, 0, sizeof rp); /* one buffer for both, as mach_msg() */
		rq.ndr = 0x0000000001000000ull; /* NDR_record: little endian */
		rq.flavor = 1; rq.cnt = 12;
		/* bits: remote COPY_SEND (19), local MAKE_SEND_ONCE (21) */
		memcpy(&rp, &rq, sizeof rq);
		kr = mach_msg2_trap(&rp, 1 | 2 | MACH64_SEND_KOBJECT_CALL, (19 | (21 << 8)) | ((u64)sizeof rq << 32),
		    host | ((u64)reply << 32), (u64)200 << 32, (u64)reply << 32, sizeof rp, 0);
		puts_("  host_info(HOST_BASIC_INFO) over Mach IPC: kr="); putu((u64)kr); puts_(" ret="); putu((u64)rp.ret);
		puts_(" reply id="); putu((u64)rp.id); puts_("\n    max_cpus="); putu((u64)rp.max_cpus); puts_(" memory="); putu(rp.max_mem >> 20);
		puts_(" MiB host cpu_type="); putx((u32)rp.cpu_type); puts_("\n");
	}
	/* x86-only instructions, checked against known answers */
	{ u32 c = 0xffffffff; const char *t = "123456789"; for (int i = 0; i < 9; i++) __asm__("crc32b %1, %0" : "+r"(c) : "rm"((u8)t[i])); c = ~c;
	  u64 pc; __asm__("popcnt %1, %0" : "=r"(pc) : "r"(0xf0f0f0f0f0f0f0f0ULL));
	  puts_("  SSE4.2 crc32c(\"123456789\") = "); putx(c); puts_(c == 0xe3069283 ? " (correct)" : " (WRONG)");
	  puts_(", popcnt = "); putu(pc); puts_("\n"); }
	/* fork + execve an arm64 program from x86-64 code */
	if (argc > 1) {
		i64 rdx = 0; i64 pid = dsys2(SYS_UNIX(2), 0, 0, &rdx);
		if (pid >= 0 && rdx == 1) {                     /* child */
			char *av[] = { argv[1], argv[2], argv[3], 0 };
			char *ev[] = { "PATH=/bin:/usr/bin", 0 };
			sys3(SYS_UNIX(59), argv[1], av, ev);
			puts_("execve failed\n"); sys1(SYS_UNIX(1), 127);
		}
		int st = 0;
		sys4(SYS_UNIX(7), pid, &st, 0, 0);
		puts_("  x86-64 parent: child "); putu(pid); puts_(" ("); puts_(argv[1]); puts_(") exited with status "); putu((st >> 8) & 255); puts_("\n");
	}
	return 0;
}
