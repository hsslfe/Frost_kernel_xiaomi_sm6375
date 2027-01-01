// SPDX-License-Identifier: GPL-2.0-only
/* Host fixture for the exact scanner. No device access. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#define KSU_MAX_PACKAGE_NAME 256
#define GFP_KERNEL 0
#define cond_resched() ((void)0)
typedef uint32_t u32;
struct list_head { struct list_head *next, *prev; };
#include "uid-row.inc"
#define PER_USER_RANGE 100000
#define struct_size(p, member, n) (sizeof(*(p)) + sizeof((p)->member[0]) * (n))
#define list_for_each_entry(item, head, field) \
	for ((item) = (struct uid_data *)(head)->next; item; \
	     (item) = (struct uid_data *)(item)->field.next)
static void ksu_prune_allowlist(bool (*match)(uid_t, char *, void *), void *data);
struct file { const char *s; size_t length, step, calls; int error_at_eof, changed; };
static int budget;
static size_t allocated;
static void *fixture_alloc(size_t size)
{
	if (budget == 0) return NULL;
	--budget;
	allocated += size;
	return calloc(1, size);
}
#define kmalloc(n, flags) fixture_alloc(n)
#define kcalloc(n, size, flags) fixture_alloc((n) * (size))
#define kfree free
#define file_inode(fp) (fp)
#define i_size_read(fp) ((loff_t)((fp)->length + ((fp)->calls && (fp)->changed)))
#define list_empty(h) (!(h)->next)
static void list_add_tail(struct list_head *e, struct list_head *l)
{
	while (l->next) l = l->next;
	l->next = e;
}
static int kstrtou32(const char *s, int base, u32 *id)
{
	char *end;
	unsigned long x = strtoul(s, &end, base);
	if (end == s || *end || x > UINT32_MAX) return -EINVAL;
	*id = x;
	return 0;
}
static ssize_t kernel_read(struct file *f, char *buf, size_t n, loff_t *pos)
{
	size_t left = f->length - *pos;
	f->calls++;
	if (!left) return f->error_at_eof ? -EIO : 0;
	if (n > f->step) n = f->step;
	if (n > left) n = left;
	memcpy(buf, f->s + *pos, n);
	*pos += n;
	return n;
}
/* Model an atomic rename by changing the inode behind the same name. */
#define SYSTEM_PACKAGES_LIST_PATH "fixture"
#define LOOKUP_FOLLOW 1
struct path { struct file *dentry; };
static struct file *current_source;
static int refs;
static int kern_path(const char *name, int flags, struct path *path)
{
	assert(!strcmp(name, SYSTEM_PACKAGES_LIST_PATH) && flags == LOOKUP_FOLLOW);
	if (!current_source) return -ENOENT;
	path->dentry = current_source;
	refs++;
	return 0;
}
#define d_inode(d) (d)
static void path_put(struct path *path)
{
	assert(refs == 1 && path->dentry);
	refs--;
}
#include "snapshot.inc"
static bool indexed;
static void ksu_prune_allowlist(bool (*match)(uid_t, char *, void *), void *data)
{
	char pkg[64];

	assert(match == (indexed ? is_uid_indexed : is_uid_exist));
	for (int i = 0; i < 1024; i++) {
		snprintf(pkg, sizeof(pkg), "org.fixture.package%d", i);
		assert(match(10000 + i, pkg, data));
		assert(match(110000 + i, pkg, data));
		assert(!match(10000 + i + PACKAGE_BUCKETS, pkg, data));
	}
	assert(match(10001, "org.shared", data));
	assert(!match(10001, "org.missing", data));
}
static void index_test(void)
{
	char *text = malloc(64000);
	struct list_head list = {0};
	size_t used = 0;
	assert(text);
	for (int i = 0; i < 1024; i++)
		used += snprintf(text + used, 64000 - used, "org.fixture.package%d %d 0\n", i, 10000 + i);
	used += snprintf(text + used, 64000 - used, "org.shared 10001 0\n");
	struct file f = {text, used, 4096, 0, 0, 0};
	budget = 1026;
	allocated = 0;
	assert(!read_package_snapshot(&f, &list) && budget == 0);
	indexed = false;
	prune_package_snapshot(&list);
	indexed = true;
	budget = 1;
	prune_package_snapshot(&list);
	assert(!budget);
	size_t old = 4096 + 1025 * (sizeof(struct list_head) + sizeof(u32) + KSU_MAX_PACKAGE_NAME);
	assert(allocated < old / 2);
	printf("PASS shared UIDs, multi-user matching, collisions and fallback. 1025 rows used %zu requested bytes vs >=%zu previously\n", allocated, old);
	while (list.next) {
		struct list_head *row = list.next;
		list.next = row->next;
		free(row);
	}
	free(text);

	char line[300];
	int len = snprintf(line, sizeof(line), "%0255d 10001 0\n", 0);
	f = (struct file){line, (size_t)len, 3, 0, 0, 0};
	budget = 2;
	assert(!read_package_snapshot(&f, &list));
	assert(strlen(((struct uid_data *)list.next)->package) == 255);
	free(list.next);
}

static void check(const char *s, size_t step, int allocs, int io, int changed, int expected)
{
	struct file f = {s, strlen(s), step, 0, io, changed};
	struct list_head list = {0};
	int seen = 0;
	budget = allocs;
	int rc = read_package_snapshot(&f, &list);
	assert(rc == expected);
	while (list.next) {
		struct uid_data *row = (struct uid_data *)list.next;
		list.next = row->list.next;
		if (!rc) {
			assert(!strcmp(row->package, seen ? "org.two" : "org.one"));
			assert(row->uid == 10001u + seen);
		}
		free(row);
		++seen;
	}
	if (!rc) {
		assert(seen == 2);
		assert(f.calls == (f.length + step - 1)/step + 1);
	}
}
int main(void)
{
	index_test();
	const char *valid = "org.one 10001 0 /data/foo\norg.two 10002 1 /data/bar\n";
	char large[8500];
	struct file old = {0}, replacement = {0};
	current_source = &old;
	assert(check_package_source(&old) == 0 && !refs);
	current_source = &replacement;
	assert(check_package_source(&old) == -EAGAIN && !refs);
	current_source = NULL;
	assert(check_package_source(&old) == -ENOENT && !refs);
	for (size_t i=1; i <= strlen(valid); ++i)
		check(valid, i, 3, 0, 0, 0);
	for (int i=0; i<3; ++i)
		check(valid, 7, i, 0, 0, -ENOMEM);
	check(valid, 8, 3, 1, 0, -EIO);
	/* Stop at the first changed block, before allocating an entry. */
	check(valid, 8, 1, 0, 1, -EAGAIN);
	check(valid, 8, 1, 0, -1, -EAGAIN);
	check("", 4, 3, 0, 0, -ENODATA);
	check("org.one 10001 0\norg.two 10002 0", 2, 3, 0, 0, -EIO);
	check("org.one 10001 0\norg.two bad 0\n", 3, 3, 0, 0, -EINVAL);
	check("org.one 4294967296 0\n", 1, 3, 0, 0, -EINVAL);
	snprintf(large,sizeof(large),"org.one 10001 %08000d\norg.two 10002 1\n",0);
	check(large,4096,3,0,0,0);
	snprintf(large,sizeof(large),"%0300d 10001 1\n",0);
	check(large,4096,3,0,0,-EINVAL);
	check("org.one +10001 0\n", 1, 3, 0, 0, -EINVAL);
	check("org.one 4294967295 0\n", 1, 3, 0, 0, -EINVAL);
	check("org.one 10001  \n", 1, 3, 0, 0, -EINVAL);
	check("org.one 10001 0\r\n", 1, 3, 0, 0, -EINVAL);
	check("org.one  0\n", 1, 3, 0, 0, -EINVAL);
	puts("PASS source replacement, lookup failure and reference balance");
	puts("PASS package list boundaries, long metadata, failures and read counts");
}
