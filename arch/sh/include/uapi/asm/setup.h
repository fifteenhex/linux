/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
#ifndef _UAPI__ASM_SH_SETUP_H
#define _UAPI__ASM_SH_SETUP_H

/*
 * 512, the asm-generic default, is not much for a board that is told what to
 * do entirely on its command line: a console, a root, an ip= and half a dozen
 * programs to start with their arguments reaches it easily, and what does not
 * fit is dropped in silence - setup_arch() strscpy()s into a buffer this size,
 * so the tail simply is not there, and the first anyone knows of it is a
 * program whose arguments were cut in half.
 *
 * There is room: the bootloader writes the line into boot_params_page at
 * offset 0x100 (see asm/setup.h) and that page is PAGE_SIZE, so 3840 bytes
 * are available. U-Boot strcpy()s the whole of bootargs in without a length
 * of its own. 2048 is what several other architectures settled on.
 */
#define COMMAND_LINE_SIZE	2048

#endif /* _UAPI__ASM_SH_SETUP_H */
