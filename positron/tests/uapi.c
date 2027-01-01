// SPDX-License-Identifier: GPL-2.0-only
#include <stdbool.h>
#include <stddef.h>
#include "uapi/supercall.h"

_Static_assert(KERNEL_SU_UAPI_VERSION == 7, "unexpected KernelSU Next UAPI");
_Static_assert(sizeof(struct ksu_get_info_cmd) == 16, "get_info size changed");
_Static_assert(offsetof(struct ksu_get_info_cmd, uapi_version) == 12,
	       "get_info version offset changed");
_Static_assert(sizeof(struct ksu_get_info_legacy_cmd) == 12,
	       "legacy get_info size changed");
_Static_assert(sizeof(struct ksu_new_get_allow_list_cmd) == 4,
	       "unexpected UID list header size");
_Static_assert(offsetof(struct ksu_new_get_allow_list_cmd, uids) == 4,
	       "unexpected UID array offset");
_Static_assert(offsetof(struct ksu_get_allow_list_cmd, count) == 512,
	       "legacy UID count moved");
_Static_assert(sizeof(struct ksu_get_feature_cmd) == 24 &&
	       offsetof(struct ksu_get_feature_cmd, value) == 8 &&
	       offsetof(struct ksu_get_feature_cmd, supported) == 16,
	       "unexpected feature query layout");
_Static_assert(KSU_IOCTL_NEW_GET_ALLOW_LIST != KSU_IOCTL_GET_ALLOW_LIST,
	       "legacy and current list commands overlap");
_Static_assert(sizeof(struct ksu_lookup_symbols_cmd) == 24 &&
	       _IOC_NR(KSU_IOCTL_LOOKUP_SYMBOLS) == 22, "symbol lookup ABI");
_Static_assert(sizeof(struct ksu_uid_policy) == 8 &&
	       sizeof(struct ksu_get_uid_policy_snapshot_cmd) == 32 &&
	       offsetof(struct ksu_get_uid_policy_snapshot_cmd, generation) == 8 &&
	       offsetof(struct ksu_get_uid_policy_snapshot_cmd, count) == 20 &&
	       offsetof(struct ksu_get_uid_policy_snapshot_cmd, manager_appid) == 24 &&
	       KSU_IOCTL_GET_UID_POLICY_SNAPSHOT == _IOWR('K', 24, struct ksu_get_uid_policy_snapshot_cmd),
	       "UID policy snapshot ABI");
_Static_assert(sizeof(struct ksu_uid_policy_event) == 8 &&
	       sizeof(struct ksu_get_uid_policy_event_fd_cmd) == 16 &&
	       KSU_IOCTL_GET_UID_POLICY_EVENT_FD == _IOW('K', 25, struct ksu_get_uid_policy_event_fd_cmd),
	       "UID policy event ABI");
_Static_assert(sizeof(struct ksu_check_fastbootd_cmd) == 1 &&
	       KSU_IOCTL_CHECK_FASTBOOTD == _IOC(_IOC_READ, 'K', 23, 0),
	       "fastbootd request ABI");
