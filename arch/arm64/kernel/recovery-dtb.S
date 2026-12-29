/* SPDX-License-Identifier: GPL-2.0-only */
/* Kept inside _edata/_end; never append a blob after Image. */
.section .init.recovery.dtb, "a"
.balign 8
.incbin RECOVERY_DTB_FILE
/* Writable room for the loader's chosen properties; part of image_size. */
.space 8192
