// SPDX-License-Identifier: GPL-2.0-only
// Exercise the actual 5.4 UID hook body in a host process. Kernel-only
// helpers are test doubles. No phone, driver or elevated access is needed.
#define _GNU_SOURCE
#include <errno.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#define KERNEL_VERSION(x, y, z) (((x) << 16) + ((y) << 8) + (z))
#define LINUX_VERSION_CODE KERNEL_VERSION(5, 4, 302)
#define unlikely(x) (x)
#define pr_info(...) ((void)0)

enum { MANAGER = 10234, APP = 10235 };
static int removals, installs, other_uids;
static int is_uid_manager(uid_t uid) { return uid == MANAGER; }
static int ksu_is_allow_uid_for_current(uid_t uid) { return is_uid_manager(uid); }
static void disable_seccomp(void) { removals++; }
static int ksu_install_fd(void) { return ++installs; }
static void ksu_handle_umount(uid_t old_uid, uid_t new_uid)
{
    if (old_uid != 0 || new_uid != APP)
        abort();
    other_uids++;
}

/* The host test checks filter inheritance only. */
#define CONFIG_KSU_SUSFS 1
static inline void ksu_susfs_mark_umounted(uid_t uid) { (void)uid; }
#include "uid-hook.inc"

static int check_filter(void)
{
    if (prctl(PR_GET_SECCOMP, 0, 0, 0, 0) != SECCOMP_MODE_FILTER)
        return 0;
    errno = 0;
    return syscall(SYS_getppid) == -1 && errno == EACCES;
}

int main(void)
{
    /* A real, process-local filter denying one harmless syscall. */
    struct sock_filter code[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getppid, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EACCES),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
    };
    struct sock_fprog filter = { .len = sizeof(code) / sizeof(*code), .filter = code };
    if (syscall(SYS_getppid) < 0 ||
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
        prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter, 0, 0)) {
        perror("host filter setup");
        return 1;
    }
    if (!check_filter() || ksu_handle_setresuid(0, MANAGER) ||
        installs != 1 || other_uids || !check_filter())
        return 2;
    if (removals)
        return 42;  /* R2 negative control must reach exactly this branch. */
    if (ksu_handle_setresuid(0, APP) || installs != 1 || other_uids != 1 ||
        removals || !check_filter())
        return 3;
    puts("PASS manager and ordinary UID paths with mocked kernel helpers");
    puts("PASS host filter returned EACCES before and after the UID hook");
    return 0;
}
