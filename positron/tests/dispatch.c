// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "uapi/supercall.h"

typedef uint16_t u16;
typedef atomic_int atomic_t;
#define ATOMIC_INIT(x) (x)
#define atomic_xchg atomic_exchange
#define atomic_set atomic_store
#define CONFIG_KSU_SUSFS 1
#define __user
#define GFP_KERNEL 0
#define pr_info(...) ((void)0)

static bool ksu_late_loaded, fail_alloc, bad_count;
static atomic_int post, boot, storage, started;
static int live, writes, fail_write, forced_checks;

static void on_post_fs_data(void) { post++; }
static void on_boot_completed(void) { boot++; }
static void on_module_mounted(void) {}
static void susfs_start_sdcard_monitor_fn(void) { storage++; }

static int copy_from_user(void *dst, const void *src, size_t n)
{
	if (!src)
		return 1;
	memcpy(dst, src, n);
	return 0;
}

static int copy_to_user(void *dst, const void *src, size_t n)
{
	if (++writes == fail_write)
		return 1;
	memcpy(dst, src, n);
	return 0;
}

static int ksu_get_feature(__u32 id, __u64 *value, bool *supported)
{
	if (id > 2)
		return -EINVAL;
	*supported = id != 0;
	*value = id ? 42 : 0;
	return id == 2 ? -EIO : 0;
}

static bool ksu_feature_is_forced(__u32 id)
{
	assert(id == 1);
	forced_checks++;
	return true;
}

static void *kvmalloc_array(size_t count, size_t size, int flags)
{
	assert(flags == GFP_KERNEL && count && count <= UINT16_MAX);
	if (fail_alloc)
		return NULL;
	live++;
	return malloc(count * size);
}

static void kvfree(void *ptr)
{
	if (ptr)
		live--;
	free(ptr);
}

static bool ksu_get_allow_list(int *ids, u16 capacity, u16 *count,
			       u16 *total, bool allow)
{
	assert(!!ids == !!capacity);
	for (int i = 0; i < capacity; i++)
		ids[i] = i + allow;
	*count = capacity + bad_count;
	*total = UINT16_MAX;
	return true;
}

/* Simulate a two-entry profile table behind the real UAPI 7 copy handler. */
typedef uint32_t u32;
#define U16_MAX UINT16_MAX
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define u64_to_user_ptr(ptr) ((void *)(uintptr_t)(ptr))
static int ksu_get_uid_policy_snapshot(struct ksu_get_uid_policy_snapshot_cmd *cmd,
				       struct ksu_uid_policy *entries)
{
	cmd->generation = 7;
	cmd->count = 2;
	cmd->manager_appid = 10010;
	if (cmd->capacity < cmd->count)
		return -ENOSPC;
	entries[0] = (struct ksu_uid_policy){ .uid = 10020, .allow_su = 1 };
	entries[1] = (struct ksu_uid_policy){ .uid = 10030 };
	return 0;
}

#include "handlers.inc"

static void snapshots(void)
{
	struct ksu_uid_policy entries[2] = {0};
	struct ksu_get_uid_policy_snapshot_cmd cmd = { .entries = (uintptr_t)entries };

	assert(ksu_uid_policy_get_snapshot(NULL) == -EFAULT);
	cmd.reserved[2] = 1;
	assert(ksu_uid_policy_get_snapshot(&cmd) == -EINVAL);
	cmd.reserved[2] = 0;
	assert(ksu_uid_policy_get_snapshot(&cmd) == -ENOSPC);
	assert(cmd.count == 2 && cmd.generation == 7 && cmd.manager_appid == 10010);
	cmd.capacity = 1;
	assert(ksu_uid_policy_get_snapshot(&cmd) == -ENOSPC && !entries[0].uid);
	cmd.capacity = UINT32_MAX;
	fail_alloc = true;
	assert(ksu_uid_policy_get_snapshot(&cmd) == -ENOMEM);
	fail_alloc = false;
	for (int i = 1; i <= 2; i++) {
		fail_write = writes + i;
		assert(ksu_uid_policy_get_snapshot(&cmd) == -EFAULT && !live);
	}
	fail_write = 0;
	assert(!ksu_uid_policy_get_snapshot(&cmd) && !live);
	assert(entries[0].uid == 10020 && entries[0].allow_su);
	assert(entries[1].uid == 10030 && !entries[1].allow_su);
	puts("PASS UID policy size queries, reserved fields, allocation limits and copy faults");
}

static void queries(void)
{
	struct ksu_get_feature_cmd q = { .feature_id = UINT32_MAX };
	struct ksu_new_get_allow_list_cmd *list =
		malloc(sizeof(*list) + UINT16_MAX * sizeof(__u32));

	assert(list && do_get_feature(NULL) == -EFAULT);
	assert(do_get_feature(&q) == -EINVAL);
	q.feature_id = 2;
	assert(do_get_feature(&q) == -EIO && !writes && !forced_checks);
	q.feature_id = 0;
	assert(!do_get_feature(&q) && !q.supported && !q.value);
	q.feature_id = 1;
	assert(!do_get_feature(&q) && q.value == 42 && q.supported == 3);
	fail_write = writes + 1;
	assert(do_get_feature(&q) == -EFAULT);
	fail_write = 0;
	assert(do_new_get_allow_list_common(NULL, false) == -EFAULT);
	list->count = 0;
	assert(!do_new_get_allow_list_common(list, false));
	assert(!list->count && list->total_count == UINT16_MAX);
	list->count = UINT16_MAX;
	assert(!do_new_get_allow_list_common(list, true));
	assert(list->uids[0] == 1 && list->uids[UINT16_MAX - 1] == UINT16_MAX);
	list->count = 3;
	fail_alloc = true;
	assert(do_new_get_allow_list_common(list, false) == -ENOMEM);
	fail_alloc = false;
	for (int i = 1; i <= 2; i++) {
		writes = 0;
		fail_write = i;
		assert(do_new_get_allow_list_common(list, false) == -EFAULT && !live);
	}
	fail_write = writes = 0;
	bad_count = true;
	assert(do_new_get_allow_list_common(list, false) == -EFAULT);
	assert(!writes && !live);
	free(list);
	puts("PASS feature errors and flags, UID bounds, copy faults and allocation balance");
}

static pthread_barrier_t barrier;
static void *notify(void *arg)
{
	pthread_barrier_wait(&barrier);
	for (int i = 0; i < 100; i++) {
		int ret = do_report_event(arg);
		assert(ret == 0 || ret == 1);
		started += ret;
	}
	return NULL;
}

static void burst(unsigned int event)
{
	struct ksu_report_event_cmd cmd = { .event = event };
	enum { threads = 8 };
	pthread_t t[threads];

	assert(!pthread_barrier_init(&barrier, NULL, threads));
	for (int i = 0; i < threads; i++)
		assert(!pthread_create(&t[i], NULL, notify, &cmd));
	for (int i = 0; i < threads; i++)
		assert(!pthread_join(t[i], NULL));
	assert(!pthread_barrier_destroy(&barrier));
}

int main(int argc, char **argv)
{
	(void)argv;
	ksu_late_loaded = argc > 1;
	if (!ksu_late_loaded) {
		queries();
		snapshots();
	}
	assert(do_report_event(NULL) == -EFAULT);
	for (int epoch = 1; epoch <= 2; epoch++) {
		burst(EVENT_POST_FS_DATA);
		burst(EVENT_BOOT_COMPLETED);
		burst(EVENT_SERVICES);
		assert(started == epoch && post == !ksu_late_loaded);
		assert(boot == !ksu_late_loaded && storage == boot);
	}
	printf("PASS concurrent boot and soft reboot events (late load %d)\n", ksu_late_loaded);
	return 0;
}
