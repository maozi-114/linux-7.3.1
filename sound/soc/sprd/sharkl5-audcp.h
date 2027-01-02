/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef SHARKL5_AUDCP_H
#define SHARKL5_AUDCP_H
int sharkl5_vbc_command(struct device *dev, u16 cmd, u32 id, u32 stream,
			 const void *payload, size_t len);
#endif
