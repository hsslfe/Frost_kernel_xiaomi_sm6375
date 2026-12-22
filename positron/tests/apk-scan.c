// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;
struct file {
	unsigned char data[70000];
	loff_t size;
};
static struct file apk;
static int reads, short_at, allocations, live, open_files, checks;
static bool fail_alloc, certificate_ok;

#define GFP_KERNEL 0
#define IS_ERR(ptr) ((ptr) == NULL)
#define pr_err(...) ((void)0)

static void *kvmalloc(size_t size, int flags)
{
	assert(!flags && size <= 65557);
	allocations++;
	if (fail_alloc)
		return NULL;
	live++;
	return malloc(size);
}

static void kvfree(void *p)
{
	assert(p && live == 1);
	live--;
	free(p);
}

static struct file *ksu_filp_open_nonotify(char *path, int flags)
{
	assert(path && flags == (O_RDONLY | O_NOATIME));
	open_files++;
	return &apk;
}

static void filp_close(struct file *f, int unused)
{
	assert(f == &apk && !unused && open_files == 1);
	open_files--;
}

static loff_t generic_file_llseek(struct file *f, int off, int whence)
{
	assert(!off && whence == SEEK_END);
	return f->size;
}

static ssize_t kernel_read(struct file *f, void *buf, size_t n, loff_t *pos)
{
	assert(*pos >= 0 && *pos <= f->size && n <= (size_t)(f->size - *pos));
	if (++reads == short_at && n)
		n--;
	memcpy(buf, f->data + *pos, n);
	*pos += n;
	return n;
}

/* Isolate ZIP parsing from the unchanged certificate verifier. */
static bool check_block(struct file *f, loff_t *pos, loff_t end,
			unsigned size, const char *hash)
{
	assert(f == &apk && *pos <= end && size == 1 && hash);
	checks++;
	return certificate_ok;
}

#include "apk.inc"

static void put32(int off, u32 v)
{
	memcpy(apk.data + off, &v, sizeof(v));
}

static void fixture(int comment, int pairs)
{
	int cd = 8 + pairs * 12 + 24;
	int i;

	memset(&apk, 0, sizeof(apk));
	apk.size = cd + 22 + comment;
	put32(0, cd - 8);
	for (i = 0; i < pairs; i++) {
		put32(8 + i * 12, 4);
		put32(16 + i * 12, 0x7109871a);
	}
	put32(cd - 24, cd - 8);
	memcpy(apk.data + cd - 16, "APK Sig Block 42", 16);
	put32(cd, 0x06054b50);
	put32(cd + 16, cd);
	apk.data[cd + 20] = comment & 255;
	apk.data[cd + 21] = comment >> 8;
}

static void verify(bool expected)
{
	reads = allocations = checks = 0;
	assert(check_v2_signature("fixture", 1, "mock") == expected);
	assert(!live && !open_files);
}

int main(void)
{
	int i, total;
	const int lengths[] = { 0, 1, 21, 22, 255, 256, 65535 };

	certificate_ok = true;
	for (size_t j = 0; j < sizeof(lengths) / sizeof(lengths[0]); j++) {
		fixture(lengths[j], 1);
		verify(true);
		assert(allocations == !!lengths[j] && checks == 1);
		total = reads;
		for (i = 1; i <= total; i++) {
			short_at = i;
			verify(false);
		}
		short_at = 0;
		fail_alloc = true;
		verify(!lengths[j]);
		fail_alloc = false;
	}
	for (i = -1; i < 22; i++) {
		apk.size = i;
		verify(false);
		assert(!allocations && !reads);
	}
	fixture(0, 2);
	verify(false);
	assert(checks == 1);
	fixture(0, 1);
	certificate_ok = false;
	verify(false);
	certificate_ok = true;
	put32(44 + 16, UINT32_MAX);
	verify(false);
	fixture(256, 1);
	apk.data[44 + 21] = 0;
	verify(false);
	puts("PASS APK footer fast path, ZIP comments, short reads, allocation failures and malformed metadata");
	return 0;
}
