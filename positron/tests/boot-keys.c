// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "uapi/supercall.h"

#define HZ 250
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define DEFINE_SPINLOCK(x) pthread_mutex_t x = PTHREAD_MUTEX_INITIALIZER
#define spin_lock_irqsave(l, f) do { (f) = 0; assert(!pthread_mutex_lock(l)); } while (0)
#define spin_unlock_irqrestore(l, f) do { assert(!(f)); assert(!pthread_mutex_unlock(l)); } while (0)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define __user
static bool ksu_input_hook, ksu_late_loaded, ksu_boot_completed;
static unsigned long jiffies;
static int copy_to_user(void *dst, const void *src, size_t size)
{
	if (!dst)
		return 1;
	memcpy(dst, src, size);
	return 0;
}
#include "keys.inc"

static void reset(void)
{
	ksu_input_hook = true;
	ksu_late_loaded = ksu_boot_completed = false;
	down_presses = up_taps = up_deadline = jiffies = 0;
	up_held = rescue_requested = false;
}
static void key(unsigned int code, int value)
{
	unsigned int type = EV_KEY;
	assert(!ksu_handle_input_handle_event(&type, &code, &value));
}
static void tap(unsigned int code)
{
	key(code, 1);
	key(code, 0);
}
static void finish(bool rescue, bool safe)
{
	struct ksu_check_fastbootd_cmd cmd = { .requested = 2 };

	assert(!ksu_is_fastbootd_requested());
	ksu_stop_input_hook_runtime();
	assert(do_check_fastbootd(NULL) == -EFAULT);
	assert(!do_check_fastbootd(&cmd) && cmd.requested == rescue);
	assert(ksu_is_safe_mode() == safe);
	for (int i = 0; i < 4; ++i) {
		tap(KEY_VOLUMEUP);
		tap(KEY_VOLUMEDOWN);
	}
	assert(ksu_is_safe_mode() == safe && ksu_is_fastbootd_requested() == rescue);
	ksu_boot_completed = true;
	assert(!ksu_is_fastbootd_requested());
}
static void *burst(void *unused)
{
	(void)unused;
	for (int i = 0; i < 1000; i++)
		tap(KEY_VOLUMEUP);
	return NULL;
}
int main(void)
{
	pthread_t threads[4];

	for (int count = 0; count < 5; count++) {
		reset();
		for (int i = 0; i < count; i++)
			tap(KEY_VOLUMEUP);
		finish(count >= 3, false);
	}
	reset();
	key(KEY_VOLUMEUP, 1);
	for (int i = 0; i < 50; i++)
		key(KEY_VOLUMEUP, 2);
	key(KEY_VOLUMEUP, 0);
	tap(KEY_VOLUMEUP);
	key(KEY_VOLUMEUP, 1);
	finish(false, false);
	for (int i = 0; i <= 1; i++) {
		reset();
		jiffies = ULONG_MAX - HZ;
		tap(KEY_VOLUMEUP);
		tap(KEY_VOLUMEUP);
		jiffies += 5 * HZ + i;
		tap(KEY_VOLUMEUP);
		finish(!i, false);
	}
	reset();
	tap(KEY_VOLUMEUP);
	tap(KEY_VOLUMEUP);
	tap(KEY_POWER);
	tap(KEY_VOLUMEUP);
	finish(false, false);
	reset();
	for (int i = 0; i < 3; i++)
		tap(KEY_VOLUMEUP);
	ksu_late_loaded = true;
	finish(false, false);
	reset();
	for (int i = 0; i < 3; i++)
		tap(KEY_VOLUMEUP);
	for (int i = 0; i < 3; i++)
		tap(KEY_VOLUMEDOWN);
	finish(false, true);
	reset();
	for (int i = 0; i < 4; i++)
		assert(!pthread_create(&threads[i], NULL, burst, NULL));
	ksu_stop_input_hook_runtime();
	bool latched = ksu_is_fastbootd_requested();
	for (int i = 0; i < 4; i++)
		assert(!pthread_join(threads[i], NULL));
	assert(latched == ksu_is_fastbootd_requested());
	puts("PASS fastbootd gesture, timeout, repeat filtering, safe mode priority and shutdown");
}
