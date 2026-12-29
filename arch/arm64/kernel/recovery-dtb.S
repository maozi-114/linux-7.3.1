/* SPDX-License-Identifier: GPL-2.0-only */
/* Live OF properties and aliases retain pointers into this blob. */
/* Keep it writable for /chosen handoff and resident after free_initmem(). */
.section .recovery.dtb, "aw"
.balign 8
.incbin RECOVERY_DTB_FILE
/* Writable room for the loader's chosen properties; part of image_size. */
.space 8192
