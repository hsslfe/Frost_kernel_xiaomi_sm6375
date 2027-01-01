// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include "uapi/app_profile.h"

typedef uint32_t u32;
#define FILE_MAGIC 0x7f4b5355
#define KERNEL_SU_ALLOWLIST "/fixture"
#define KSU_DEFAULT_SELINUX_DOMAIN "u:r:test:s0"
#define __strscpy_pad(src,dst,len) snprintf(src,len,"%s",dst)
#define IS_ERR(p) (!(p))
#define pr_info(...) ((void)0)
#define pr_err(...) ((void)0)
#define pr_warn(...) ((void)0)
struct file { int dummy; };
static struct file fp_fixture;
static unsigned char records[8 + 2 * sizeof(struct app_profile)];
static size_t limit;
static int saved, loaded, closed, reject, io_error;
static struct file *filp_open(const char *path, int flags, int mode)
{
	assert(!strcmp(path, KERNEL_SU_ALLOWLIST) && (flags & O_ACCMODE) == O_RDONLY && !mode);
	return &fp_fixture;
}
static ssize_t kernel_read(struct file *fp, void *buf, size_t len, loff_t *off)
{
	assert(fp == &fp_fixture && (size_t)*off <= limit);
	if (io_error && *off == 784)
		return -EIO;
	if (len > limit - *off)
		len = limit - *off;
	memcpy(buf, records + *off, len);
	*off += len;
	return len;
}
static void filp_close(struct file *fp, void *id)
{
	assert(fp == &fp_fixture && !id);
	closed++;
}
static void ksu_show_allow_list(void) {}
static void ksu_persistent_allow_list(void) { saved++; }
static int ksu_set_app_profile(struct app_profile *p)
{
	assert(p->version == KSU_APP_PROFILE_VER);
	assert(!strcmp(p->key, "example"));
	assert(p->rp_config.profile.flags == (records[4] == 4 ? 0 : FLAG_KSU_NO_NEW_PRIVS));
	loaded++;
	return reject == loaded ? -ENOMEM : 0;
}
#include "loader.inc"

static void run(u32 version, size_t len, int fail, int io, int expected)
{
	struct app_profile p = { .version = version, .key = "example", .allow_su = true };
	const u32 header[] = { FILE_MAGIC, version };
	size_t step = version < 4 ? 776 : sizeof(p);

	memcpy(records, header, 8);
	memcpy(records + 8, &p, step);
	memcpy(records + 8 + step, &p, step);
	if (fail == -1)
		memset(records + 8 + step + sizeof(u32), 'x', sizeof(p.key));
	limit = len;
	reject = fail;
	io_error = io;
	closed = loaded = saved = 0;
	ksu_load_allow_list();
	assert(closed == 1);
	if (saved != expected) {
		fprintf(stderr, "migration v%u length=%zu failed_profile=%d read_error=%d saves=%d expected=%d\n",
			version, len, fail, io, saved, expected);
		exit(42);
	}
}
int main(void)
{
	for (u32 v = 2; v <= 3; v++) {
		run(v, 8 + 776 + 1, 0, 0, 0);
		run(v, 8 + 1552, 0, 1, 0);
		run(v, 8 + 1552, 2, 0, 0);
		run(v, 8 + 1552, -1, 0, 0);
		assert(loaded == 1);
		run(v, 8 + 1552, 0, 0, 1);
		assert(loaded == 2);
	}
	for (int i = 0; i < 8; i++)
		run(3, i, 0, 0, 0);
	run(4, sizeof(records), 0, 0, 0);
	assert(loaded == 2);
	puts("PASS complete migrations, failed and truncated reads, short headers and rejected records");
}
