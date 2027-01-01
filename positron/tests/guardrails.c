// SPDX-License-Identifier: GPL-2.0-only
/* Exercise the patched functions in isolation, without device privileges. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { unsigned val; } identity;
static identity real, effective;
#define current_uid() real
#define current_euid() effective
#define GLOBAL_ROOT_UID ((identity){0})
#define uid_eq(x, y) ((x).val == (y).val)
#define is_manager() (real.val == 10010)
#define ksu_is_allow_uid_for_current(id) ((id) == 10020)
#define KERNEL_VERSION(a,b,c) (((a)<<16) + ((b)<<8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(5,4,255)
#define KSU_COMPAT_USE_SELINUX_STATE 1
static int policy_result;
#define avc_has_perm(state, sid, target, cls, perm, audit) (policy_result)
#include "access.inc"

static void permissions(void)
{
	unsigned ids[] = {0, 10010, 10020, 10030, 110010};

	for (int i = 0; i < 5; ++i) {
		for (int j = 0; j < 5; ++j) {
			real.val = ids[i];
			effective.val = ids[j];
			assert(only_root() == (!i && !j));
			assert(only_manager() == (i == 1 && j == 1));
			assert(manager_or_root() == (i == j && i < 2));
			assert(allowed_for_su() == (i == j && (i == 1 || i == 2)));
			assert(always_allow());
		}
	}
	policy_result = -EACCES;
	assert(!require_load_policy_perm());
	policy_result = 0;
	assert(require_load_policy_perm());
	puts("PASS SELinux policy permission results");
	puts("PASS 25 real and effective identity combinations");
}

struct callback_head { void (*func)(struct callback_head *); };
struct task { int flags; struct callback_head *pending; };
static struct task tasks[2], *current = tasks;
static int allocations, releases, scans;
static bool oom, reject;
#define PF_EXITING 1
#define PF_KTHREAD 2
#define pr_warn(...) ((void)0)
#define pr_warn_ratelimited(...) ((void)0)
#define __user
struct file { bool session; };
static bool ksu_is_su_session_fd(const struct file *file) { return file->session; }
static long record_call(void *arg)
{
	return ++*(int *)arg;
}
static const struct {
	unsigned int cmd;
	long (*handler)(void *);
	bool (*perm_check)(void);
	bool allow_su_session;
} ksu_ioctl_handlers[] = {
	{1, record_call, only_root, false},
	{2, record_call, only_manager, true},
	{3, record_call, NULL, true},
	{4, record_call, always_allow, false},
	{0, NULL, NULL, false},
};
#include "dispatch.inc"

static void dispatch(void)
{
	struct file regular = {false}, session = {true};
	int calls = 0;

	real.val = effective.val = 10030;
	assert(ksu_supercall_handle_ioctl(&regular, 1, &calls) == -EPERM);
	assert(ksu_supercall_handle_ioctl(&session, 1, &calls) == -EPERM);
	assert(ksu_supercall_handle_ioctl(&regular, 2, &calls) == -EPERM);
	assert(ksu_supercall_handle_ioctl(&session, 3, &calls) == -EPERM);
	assert(ksu_supercall_handle_ioctl(&regular, 5, &calls) == -ENOTTY);
	assert(ksu_supercall_handle_ioctl(&regular, 4, &calls) == 1);
	assert(ksu_supercall_handle_ioctl(&session, 2, &calls) == 2);
	real.val = effective.val = 10010;
	assert(ksu_supercall_handle_ioctl(&regular, 2, &calls) == 3);
	real.val = 0;
	assert(ksu_supercall_handle_ioctl(&regular, 1, &calls) == -EPERM);
	effective.val = 0;
	assert(ksu_supercall_handle_ioctl(&regular, 1, &calls) == 4);
	puts("PASS command policies, missing checks and session exceptions");
}

#define kzalloc(n, gfp) (oom ? NULL : (allocations++, calloc(1, n)))
#define kfree(p) do { releases++; free(p); } while (0)
#define track_throne(prune) do { assert(!(prune)); scans++; } while (0)
#define TWA_RESUME 1
static struct callback_head *task_work_cancel(struct task *t,
					     void (*fn)(struct callback_head *))
{
	struct callback_head *cb = t->pending;

	if (!cb || cb->func != fn)
		return NULL;
	t->pending = NULL;
	return cb;
}
static int task_work_add(struct task *t, struct callback_head *cb, int resume)
{
	assert(!t->pending && resume);
	if (reject)
		return -ESRCH;
	t->pending = cb;
	return 0;
}
#include "events.inc"

static void drain(void)
{
	struct callback_head *cb = current->pending;

	assert(cb);
	current->pending = NULL;
	cb->func(cb);
}
static void notifications(void)
{
	oom = true;
	ksu_defer_track_throne();
	assert(!current->pending);
	oom = false;
	for (int i = 0; i < 1000; ++i)
		ksu_defer_track_throne();
	assert(allocations == 1);
	current = tasks + 1;
	ksu_defer_track_throne();
	current->flags = PF_EXITING;
	drain();
	assert(!scans);
	current = tasks;
	drain();
	assert(scans == 1);
	ksu_defer_track_throne();
	reject = true;
	ksu_defer_track_throne();
	assert(!current->pending && releases == allocations);
	reject = false;
	ksu_defer_track_throne();
	drain();
	assert(scans == 2 && releases == allocations);
	puts("PASS notification bursts, independent tasks, exit and allocation failures");
}

struct watch_dir { int ready, error; };
static int attempts, waits, freezer;
static int watch_one_dir(struct watch_dir *wd)
{
	return ++attempts > wd->ready ? 0 : wd->error;
}
#define msecs_to_jiffies(t) (t)
static void set_freezable(void) { ++freezer; }
static void freezable_schedule_timeout_interruptible(unsigned int delay)
{
	assert(freezer == 1 && waits < 4);
	assert(delay == (250u << waits));
	++waits;
}
#include "storage.inc"

static void storage(int ready, int err, int result, int expected)
{
	struct watch_dir wd = {ready, err};

	attempts = waits = freezer = 0;
	assert(susfs_watch_storage(&wd) == result);
	assert(waits == expected && attempts == expected + 1);
	assert(freezer == !!expected);
}
int main(void)
{
	permissions();
	dispatch();
	notifications();
	storage(0, 0, 0, 0);
	storage(4, -ENOENT, 0, 4);
	storage(2, -EAGAIN, 0, 2);
	storage(5, -ENOENT, -ENOENT, 4);
	storage(1, -ENOMEM, -ENOMEM, 0);
	storage(1, -EACCES, -EACCES, 0);
	puts("PASS bounded storage retries and freezer wait sequencing");
}
