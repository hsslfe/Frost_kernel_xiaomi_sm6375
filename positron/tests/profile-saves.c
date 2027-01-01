// SPDX-License-Identifier: GPL-2.0-only
/* Run the real save callback with an in-memory VFS and a single init task. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "uapi/app_profile.h"

typedef uint32_t u32;
typedef atomic_int atomic_t;
#define ATOMIC_INIT(v) (v)
#define atomic_xchg atomic_exchange
#define atomic_set atomic_store
#define FILE_MAGIC 0x7f4b5355
#define FILE_FORMAT_VERSION 4
#define KERNEL_SU_ALLOWLIST "/fixture"
#define pr_err(...) do { if (0) fprintf(stderr, __VA_ARGS__); } while (0)
#define PTR_ERR(fp) ((long)-EIO)
#define pr_warn(...) ((void)0)
#define IS_ERR(p) (!(p))
#define rcu_read_lock() ((void)0)
#define rcu_read_unlock() ((void)0)
#define TWA_RESUME 1
#define PIDTYPE_PID 1
struct callback_head { void (*func)(struct callback_head *); };
struct task_struct { int refs; };
struct file { int f_path; };
struct cred { int id; };
struct perm_data { struct app_profile profile; };
static struct task_struct task;
static struct callback_head *pending;
static struct file fixture;
static struct cred original, temporary, *ksu_cred = &temporary;
static struct perm_data profiles[2];
static int init_pid_ns, fail, queues, calls, truncates, open_files, creds, locked;
static bool follow_up;
static unsigned char data[8 + 2 * sizeof(struct app_profile)];
static size_t bytes;
static int find_pid_ns(int pid, int *ns)
{
	assert(pid == 1 && ns == &init_pid_ns);
	return pid;
}
static struct task_struct *get_pid_task(int pid, int type)
{
	assert(pid == 1 && type == PIDTYPE_PID);
	if (fail == -1)
		return NULL;
	task.refs++;
	return &task;
}
static void put_task_struct(struct task_struct *p) { assert(p == &task && task.refs-- == 1); }
static int task_work_add(struct task_struct *p, struct callback_head *cb, int how)
{
	assert(p == &task && how == TWA_RESUME && !pending);
	if (fail == -2)
		return -ESRCH;
	pending = cb;
	queues++;
	return 0;
}
static const struct cred *override_creds(struct cred *c)
{
	assert(c == ksu_cred && creds++ == 0);
	return &original;
}
static void revert_creds(const struct cred *c) { assert(c == &original && creds-- == 1); }
static struct file *filp_open(const char *path, int flags, int mode)
{
	assert(creds && !strcmp(path, KERNEL_SU_ALLOWLIST) && (flags & O_NOFOLLOW) && mode == 0644);
	if (fail == -3)
		return NULL;
	assert(open_files++ == 0);
	bytes = calls = 0;
	return &fixture;
}
static void filp_close(struct file *fp, void *owner)
{
	assert(!owner && fp == &fixture && open_files-- == 1);
}
static long vfs_truncate(int *path, loff_t len)
{
	assert(path == &fixture.f_path && !len && !locked && open_files == 1);
	truncates++;
	bytes = 0;
	return 0;
}
#define hash_for_each(tbl, i, p, member) for ((i)=0; (i)<2 && ((p)=&profiles[i]); ++(i))
#define mutex_lock(x) assert(locked++ == 0)
#define mutex_unlock(x) assert(locked-- == 1)
void ksu_persistent_allow_list(void);
static ssize_t ksu_kernel_write_compat(struct file *fp, const void *buf, size_t size, loff_t *pos)
{
	assert(fp == &fixture && (size_t)*pos == bytes && bytes + size <= sizeof(data));
	if (follow_up) {
		follow_up = false;
		ksu_persistent_allow_list();
		ksu_persistent_allow_list();
	}
	if (++calls == fail)
		size--;
	memcpy(data + bytes, buf, size);
	bytes += size;
	*pos += size;
	return size;
}
#include "saver.inc"

static void drain(void)
{
	struct callback_head *cb = pending;
	assert(cb);
	pending = NULL;
	cb->func(cb);
	assert(!task.refs && !creds && !open_files && !locked);
}
static void *burst(void *unused)
{
	(void)unused;
	for (int i = 0; i < 1000; i++)
		ksu_persistent_allow_list();
	return NULL;
}
int main(void)
{
	pthread_t threads[4];
	const u32 header[] = { FILE_MAGIC, FILE_FORMAT_VERSION };

	for (fail = -1; fail >= -2; fail--) {
		ksu_persistent_allow_list();
		assert(!pending && !task.refs && !save_pending);
	}
	ksu_persistent_allow_list();
	drain();
	for (fail = 1; fail <= 3; fail++) {
		ksu_persistent_allow_list();
		drain();
		assert(!bytes && truncates == fail);
	}
	fail = queues = 0;
	for (int i = 0; i < 4; i++)
		assert(!pthread_create(&threads[i], NULL, burst, NULL));
	for (int i = 0; i < 4; i++)
		assert(!pthread_join(threads[i], NULL));
	assert(queues == 1);
	follow_up = true;
	drain();
	assert(queues == 2 && pending);
	profiles[1].profile.curr_uid = 10234;
	drain();
	assert(!pending && !save_pending && bytes == sizeof(data));
	assert(!memcmp(data, header, sizeof(header)));
	assert(!memcmp(data + sizeof(header), profiles, sizeof(profiles)));
	puts("PASS 4000 queued requests coalesced, concurrent follow-up, header and profile short writes");
}
