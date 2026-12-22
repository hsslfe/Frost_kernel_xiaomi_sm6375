// SPDX-License-Identifier: GPL-2.0-only
/* Exercise the actual status writers with a simulated userspace buffer. */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define __maybe_unused
#define __user
#define SUSFS_VARIANT "test"
#define SUSFS_VERSION "v0"
#define CONFIG_KSU_SUSFS_ENABLE_LOG 1
#define SUSFS_LOGI(...) (++errors)
#define SUSFS_LOGI_RL(...) (++successes)
#define SUSFS_LOGE(...) ((void)0)
#define kvzalloc(size, flags) (oom ? NULL : allocate(size))
#define IS_ERR(x) ((x) < 0)
#define kthread_run(fn, arg, name) start_thread()
#define test_and_set_bit(bit, addr) __atomic_fetch_or(addr, 1ul << (bit), __ATOMIC_SEQ_CST)

static int live, errors, successes;
static atomic_int launches, fallbacks;
static bool oom, fault, fail_start;

static void *allocate(size_t size)
{
	void *p = calloc(1, size);
	assert(p);
	live++;
	return p;
}
static void kvfree(void *p)
{
	assert(live == 1);
	live--;
	free(p);
}
static int copy_to_user(void *out, const void *src, size_t size)
{
	if (fault)
		return 1;
	memcpy(out, src, size);
	return 0;
}
static int strscpy(char *out, const char *src, size_t size)
{
	if (strlen(src) >= size)
		return -E2BIG;
	strcpy(out, src);
	return strlen(src);
}
static int start_thread(void)
{
	launches++;
	return fail_start ? -ENOMEM : 0;
}
static void susfs_disable_sdcard_not_decrypted(void)
{
	fallbacks++;
}
#include "status.inc"

static void *notify(void *arg)
{
	(void)arg;
	susfs_start_sdcard_monitor_fn();
	return NULL;
}
int main(int argc, char **argv)
{
	struct st_susfs_enabled_features info;
	struct st_susfs_variant variant;
	struct st_susfs_version version;
	pthread_t workers[16];
	char buf[4];
	size_t used = 0;
	void *ptr = &info;

	(void)argv;
	fail_start = argc > 1;
	for (int i = 0; i < 16; ++i)
		assert(!pthread_create(&workers[i], NULL, notify, NULL));
	for (int i = 0; i < 16; ++i)
		assert(!pthread_join(workers[i], NULL));
	assert(launches == 1 && fallbacks == (int)fail_start);
	assert(!copy_config_to_buf("abc", buf, &used, sizeof(buf)));
	assert(used == 3 && !strcmp(buf, "abc"));
	assert(copy_config_to_buf("d", buf + used, &used, sizeof(buf)) == -EINVAL);
	assert(used == 3 && !strcmp(buf, "abc"));
	for (int i = 0; i < 1000; ++i) {
		memset(&info, 0x55, sizeof(info));
		susfs_get_enabled_features(&ptr);
		assert(!live && !info.err);
		assert(!strcmp(info.enabled_features, "CONFIG_KSU_SUSFS_ENABLE_LOG\n"));
		assert(!info.enabled_features[sizeof(info.enabled_features) - 1]);
	}
	oom = true;
	susfs_get_enabled_features(&ptr);
	assert(info.err == -ENOMEM && !live);
	oom = false;
	fault = true;
	susfs_get_enabled_features(&ptr);
	assert(!live && errors == 2);
	fault = false;
	ptr = &variant;
	susfs_show_variant(&ptr);
	assert(!variant.err && !strcmp(variant.susfs_variant, SUSFS_VARIANT));
	ptr = &version;
	susfs_show_version(&ptr);
	assert(!version.err && !strcmp(version.susfs_version, SUSFS_VERSION));
	assert(successes == 1002);
	puts("PASS status buffer reuse, bounds, failures and concurrent startup");
}
