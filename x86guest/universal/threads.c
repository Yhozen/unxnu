// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// pthreads on XNU/wasm: create, mutex, condvar, keys, join, detach.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

#define N 4
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_key_t key;
static long counter, arrived;

static void *worker(void *p)
{
	long id = (long)p, local = 0;
	pthread_setspecific(key, (void *)(id * 100));
	for (int i = 0; i < 20000; i++) {
		pthread_mutex_lock(&mu); counter++; pthread_mutex_unlock(&mu);
		local += i % (id + 2);
		if (i % 5000 == 0) sched_yield();
	}
	pthread_mutex_lock(&mu);
	arrived++;
	pthread_cond_broadcast(&cv);
	while (arrived < N) pthread_cond_wait(&cv, &mu);   /* a barrier */
	pthread_mutex_unlock(&mu);
	return (void *)(local * 1000 + (long)pthread_getspecific(key) / 100);
}

static volatile int detached_ran;
static void *detached(void *p) { (void)p; detached_ran = 1; return 0; }

int main(void)
{
	struct utsname u; uname(&u);
	pthread_t t[N], d;
	pthread_key_create(&key, 0);
	for (long i = 0; i < N; i++)
		if (pthread_create(&t[i], 0, worker, (void *)i)) { perror("pthread_create"); return 1; }
	pthread_create(&d, 0, detached, 0); pthread_detach(d);
	long sum = 0;
	for (int i = 0; i < N; i++) {
		void *r; pthread_join(t[i], &r);
		printf("  thread %d joined: local*1000+key = %ld\n", i, (long)r);
		sum += (long)r;
	}
	while (!detached_ran) sched_yield();
	printf("%s: %d threads, mutex counter %ld (expect %d), checksum %ld, detached thread ran: %s\n",
	    u.machine, N, counter, N * 20000, sum, detached_ran ? "yes" : "no");
	return counter == N * 20000 ? 0 : 1;
}
