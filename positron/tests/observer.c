// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define __exit
#define __maybe_unused __attribute__((unused))
#define KERNEL_VERSION(a,b,c) (((a)<<16) + ((b)<<8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(5,4,255)
#define GFP_KERNEL 0
#define LOOKUP_FOLLOW 1
#define LOOKUP_DIRECTORY 2
#define MASK_SYSTEM 1
#define MASK_ADB 2
#define IS_ERR(ptr) ((intptr_t)(ptr) < 0)
#define PTR_ERR(ptr) ((int)(intptr_t)(ptr))
#define pr_info(...) ((void)0)
#define pr_warn(...) ((void)0)
#define pr_err(...) ((void)0)
#define DEFINE_MUTEX(name) pthread_mutex_t name = PTHREAD_MUTEX_INITIALIZER
#define mutex_lock(p) assert(!pthread_mutex_lock(p))
#define mutex_unlock(p) assert(!pthread_mutex_unlock(p))

typedef unsigned int u32;
struct inode { int paths, holds, marks; };
struct path { struct inode *dentry; };
struct fsnotify_mark { struct inode *owner; u32 mask; };
struct fsnotify_ops {
	int (*handle_event)(void);
	void (*free_mark)(struct fsnotify_mark *);
};
struct fsnotify_group { const struct fsnotify_ops *ops; };
static struct inode nodes[2];
static struct fsnotify_group group;
static int groups, allocations, releases, failure[2], index_now;
static bool no_group;

static int ksu_handle_inode_event(void) { return 0; }
static struct fsnotify_group *fsnotify_alloc_group(const struct fsnotify_ops *ops)
{
	if (no_group) return (void *)(intptr_t)-ENOMEM;
	assert(groups == 0);
	groups++;
	group.ops = ops;
	return &group;
}
static void fsnotify_put_group(struct fsnotify_group *p)
{
	assert(p == &group && groups == 1);
	assert(!nodes[0].marks && !nodes[1].marks);
	groups--;
}
#define fsnotify_destroy_group fsnotify_put_group
static int kern_path(const char *path, int flags, struct path *result)
{
	assert(flags == (LOOKUP_FOLLOW | LOOKUP_DIRECTORY));
	index_now = strcmp(path, "/data/system") != 0;
	if (failure[index_now] == 1) return -ENOENT;
	result->dentry = &nodes[index_now];
	result->dentry->paths++;
	return 0;
}
static struct inode *d_inode(struct inode *p) { return p; }
static void ihold(struct inode *p) { p->holds++; }
static void iput(struct inode *p) { assert(p->holds == 1); p->holds--; }
static void path_put(struct path *p) { assert(p->dentry->paths == 1); p->dentry->paths--; }
static void *kzalloc(size_t n, int flags)
{
	(void)flags;
	if (failure[index_now] == 2) return NULL;
	allocations++;
	return calloc(1, n);
}
static void kfree(void *p) { assert(p); releases++; free(p); }
static void fsnotify_init_mark(struct fsnotify_mark *m, struct fsnotify_group *p)
{
	assert(p == &group && m && groups == 1);
}
static int fsnotify_add_inode_mark(struct fsnotify_mark *m, struct inode *p, int flags)
{
	(void)flags;
	if (failure[index_now] == 3) return -ENOSPC;
	assert(p->marks == 0 && m->mask == (u32)index_now + 1);
	m->owner = p;
	p->marks++;
	return 0;
}
static void fsnotify_destroy_mark(struct fsnotify_mark *m, struct fsnotify_group *p)
{
	assert(p == &group && m->owner && m->owner->marks == 1);
	m->owner->marks--;
	m->owner = NULL;
}
static void fsnotify_put_mark(struct fsnotify_mark *m)
{
	assert(!m->owner && group.ops->free_mark);
	group.ops->free_mark(m);
}
#include "subset"

static void check_watch(int id, int active)
{
	struct watch_dir *d = id ? &g_adb_watch : &g_watch;
	assert(nodes[id].marks == active && nodes[id].holds == active);
	assert(nodes[id].paths == active && !!d->kpath.dentry == active);
	assert(!!d->inode == active && !!d->mark == active);
}
static void empty(void)
{
	check_watch(0, 0);
	check_watch(1, 0);
	assert(!g && !groups && allocations == releases);
}
static void *repeat(void *unused)
{
	(void)unused;
	for (int i = 0; i < 200; ++i) {
		assert(ksu_observer_init() == 0);
		ksu_observer_exit();
	}
	return NULL;
}
int main(void)
{
	static const int errors[] = {0, -ENOENT, -ENOMEM, -ENOSPC};
	pthread_t threads[4];

	if (!ksu_ops.free_mark) return 42;
	no_group = true;
	assert(ksu_observer_init() == -ENOMEM);
	ksu_observer_exit();
	empty();
	no_group = false;
	for (int a = 0; a < 4; ++a) {
		for (int b = 0; b < 4; ++b) {
			for (int retry = 0; retry <= 1; ++retry) {
				failure[0] = a;
				failure[1] = b;
				int expected = errors[a ? a : b];
				assert(ksu_observer_init() == expected);
				int before = allocations;
				assert(ksu_observer_init() == expected);
				/* Only failed mark registrations allocate on retry. */
				assert(allocations == before + (a == 3) + (b == 3));
				check_watch(0, !a);
				check_watch(1, !b);
				assert(groups == (!a || !b));
				if (retry) {
					failure[0] = failure[1] = 0;
					assert(ksu_observer_init() == 0);
					assert(ksu_observer_init() == 0);
					check_watch(0, 1);
					check_watch(1, 1);
				}
				ksu_observer_exit();
				ksu_observer_exit();
				empty();
			}
		}
	}
	puts("PASS group failure, 32 watch scenarios, persistent errors, retry and repeated exit");
	for (int i = 0; i < 4; ++i)
		assert(!pthread_create(&threads[i], NULL, repeat, NULL));
	for (int i = 0; i < 4; ++i)
		assert(!pthread_join(threads[i], NULL));
	empty();
	puts("PASS four concurrent callers, 800 init/exit pairs, balanced references");
}
