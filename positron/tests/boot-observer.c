// SPDX-License-Identifier: GPL-2.0-only
/* Test the boot callback with host stand-ins for kernel services. */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

typedef atomic_int atomic_t;
#define ATOMIC_INIT(n) (n)
static int atomic_cmpxchg(atomic_t *target, int old, int next)
{
	atomic_compare_exchange_strong(target, &old, next);
	return old;
}

static bool ksu_boot_completed;
#define WRITE_ONCE(var, val) ((var) = (val))
static int stops;
static void ksu_stop_input_hook_runtime(void) { stops++; }
static int error, watches, scans, warnings;
#define pr_info(...) ((void)0)
#define pr_warn(...) (++warnings)
static int ksu_observer_init(void)
{
	assert(!watches && !scans);
	watches++;
	return error;
}
static void track_throne(bool prune_only)
{
	assert(ksu_boot_completed && watches == 1 && !prune_only);
	assert(!scans);
	scans++;
}
static void ksu_avc_spoof_late_init(void) {}
#include "boot.inc"

static void *notify(void *unused)
{
	(void)unused;
	on_boot_completed();
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_t threads[8];

	(void)argv;
	error = argc > 1 ? -ENOENT : 0;
	for (int i = 0; i < 8; ++i)
		assert(!pthread_create(&threads[i], NULL, notify, NULL));
	for (int i = 0; i < 8; ++i)
		assert(!pthread_join(threads[i], NULL));
	assert(ksu_boot_completed && stops == 1 && watches == 1 && scans == 1);
	assert(warnings == !!error);
	puts("PASS concurrent boot notifications reconcile packages once");
}
