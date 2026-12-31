// SPDX-License-Identifier: GPL-2.0
/*
 * Setup kernel for a Sun3x machine
 *
 * (C) 1999 Thomas Bogendoerfer (tsbogend@alpha.franken.de)
 *
 * based on code from Oliver Jowett <oliver@jowett.manawatu.gen.nz>
 */

#include <linux/types.h>
#include <linux/mm.h>
#include <linux/seq_file.h>
#include <linux/console.h>
#include <linux/init.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/ioport.h>

#include <asm/machdep.h>
#include <asm/irq.h>
#include <asm/sun3xprom.h>
#include <asm/sun3ints.h>
#include <asm/setup.h>
#include <asm/oplib.h>
#include <asm/config.h>
#include <asm/sun3x.h>
#include <asm/machines.h>
#include <asm/idprom.h>

#include "time.h"
#include "sun3x.h"
#include "../sun3/sun3.h"

volatile char *clock_va;

void sun3_leds(unsigned char byte)
{

}

/*
 * Early console: channel A of the Z8530 (zs) at sun3x_zs_base, driven directly
 * through its registers.  In the it_shift==1 layout channel A's control
 * port is at +4 and its data port at +6; the register pointer auto-resets
 * to 0 after every access, so a plain read of the control port returns RR0.
 * The on-board I/O window is transparently mapped by head.S (TT1), so the
 * registers are reachable at their physical addresses once the MMU is on.
 * Used by earlyprintk, like mvme147_scc_write() on the MVME147.
 */
unsigned long sun3x_zs_base = SUN3X_ZS2;

static int __init sun3x_zs_setup(char *arg)
{
	if (!strcmp(arg, "1"))
		sun3x_zs_base = SUN3X_ZS1;
	return 0;
}
early_param("sun3x_zs", sun3x_zs_setup);

#define SUN3X_ZSA_CTRL		((volatile u8 *)(sun3x_zs_base + 4))
#define SUN3X_ZSA_DATA		((volatile u8 *)(sun3x_zs_base + 6))

#define ZS_RR0_TX_EMPTY		0x04
#define ZS_WR3_RX_8BITS		0xc0
#define ZS_WR3_RX_ENABLE	0x01
#define ZS_WR4_8N1_X16		0x44
#define ZS_WR5_TX_8BITS		0x60
#define ZS_WR5_TX_ENABLE	0x08
#define ZS_WR5_RTS		0x02
#define ZS_WR5_DTR		0x80

static void sun3x_scc_write_reg(u8 reg, u8 val)
{
	*SUN3X_ZSA_CTRL = reg;
	__asm__ __volatile__("nop; nop");	/* Z8530 recovery time */
	*SUN3X_ZSA_CTRL = val;
	__asm__ __volatile__("nop; nop");
}

static void sun3x_scc_init(void)
{
	static bool done;

	if (done)
		return;
	done = true;

	/* async, no parity, 1 stop bit, x16 clock; 8-bit rx/tx; enable */
	sun3x_scc_write_reg(4, ZS_WR4_8N1_X16);
	sun3x_scc_write_reg(3, ZS_WR3_RX_8BITS);
	sun3x_scc_write_reg(5, ZS_WR5_TX_8BITS | ZS_WR5_RTS | ZS_WR5_DTR);
	sun3x_scc_write_reg(3, ZS_WR3_RX_8BITS | ZS_WR3_RX_ENABLE);
	sun3x_scc_write_reg(5, ZS_WR5_TX_8BITS | ZS_WR5_TX_ENABLE |
			       ZS_WR5_RTS | ZS_WR5_DTR);
}

static void sun3x_scc_putc(char ch)
{
	while (!(*SUN3X_ZSA_CTRL & ZS_RR0_TX_EMPTY))
		barrier();
	*SUN3X_ZSA_DATA = ch;
}

void sun3x_scc_write(struct console *co, const char *str, unsigned int count)
{
	unsigned long flags;

	local_irq_save(flags);
	sun3x_scc_init();
	while (count--) {
		if (*str == '\n')
			sun3x_scc_putc('\r');
		sun3x_scc_putc(*str++);
	}
	local_irq_restore(flags);
}

/*
 * The boot PROM leaves the vertical retrace interrupt of the P4 frame buffer
 * enabled (D1 of the P4 control byte, level 4), which nothing in the kernel
 * handles before the frame buffer driver probes: the CPU would take it again
 * and again as soon as interrupts are on.  Keep the video as the PROM left it
 * and switch the interrupt off and clear it (write 1 to D2).  There may be
 * no card, which times out on the bus.
 */
#define SUN3X_P4_CTRL		(SUN3X_VIDEO_P4ID + 3)
#define SUN3X_P4_CTRL_VIDEO	0x20
#define SUN3X_P4_CTRL_INT	0x04

static void __init sun3x_p4_quiet(void)
{
	u8 ctrl;

	if (copy_from_kernel_nofault(&ctrl, (void *)SUN3X_P4_CTRL, 1))
		return;
	ctrl = (ctrl & SUN3X_P4_CTRL_VIDEO) | SUN3X_P4_CTRL_INT;
	copy_to_kernel_nofault((void *)SUN3X_P4_CTRL, &ctrl, 1);
}

static void sun3x_get_hardware_list(struct seq_file *m)
{
	seq_printf(m, "PROM Revision:\t%s\n", romvec->pv_monid);
}

/*
 *  Setup the sun3x configuration info
 */
void __init config_sun3x(void)
{

	sun3x_prom_init();

	mach_sched_init      = sun3x_sched_init;
	mach_init_IRQ        = sun3_init_IRQ;

	mach_reset           = sun3x_reboot;

	mach_hwclk           = sun3x_hwclk;
	mach_get_model       = sun3_get_model;
	mach_get_hardware_list = sun3x_get_hardware_list;

	sun3_intreg = (unsigned char *)SUN3X_INTREG;

	sun3x_p4_quiet();

	/* only the serial console is known to work anyway... */
#if 0
	switch (*(unsigned char *)SUN3X_EEPROM_CONS) {
	case 0x10:
		serial_console = 1;
		conswitchp = NULL;
		break;
	case 0x11:
		serial_console = 2;
		conswitchp = NULL;
		break;
	default:
		serial_console = 0;
		break;
	}
#endif

}

#if IS_ENABLED(CONFIG_FB_SUN3)

/*
 * On-board bwtwo of the 3/80, a P4-bus device: the P4 register at obmem
 * 0x50300000 (a read-only ID byte -- board type in the high nibble, 0 for
 * bwtwo, resolution in the low nibble -- and a control byte with the
 * VIDEO enable), and the 128 KiB of VRAM at 0x50400000, which is where the
 * P4 specification puts a monochrome card's video memory (0x400000 into its
 * 16 MiB of device space) and where the boot PROM draws.
 */
static const struct resource sun3x_bwtwo_rsrc[] __initconst = {
	DEFINE_RES_MEM_NAMED(SUN3X_VIDEO_P4ID, 4, "p4"),
	DEFINE_RES_MEM_NAMED(SUN3X_VIDEO_VRAM, 0x20000, "vram"),
};

/*
 * The on-board NCR 53C90 ESP and the gate array that does its DMA through the
 * I/O mapper, which interrupts at level 2.  The driver finds the registers
 * four bytes apart from SUN3X_ESP_BASE and the DMA engine's registers at
 * SUN3X_ESP_DMA.
 */
static const struct resource sun3x_esp_rsrc[] __initconst = {
	DEFINE_RES_MEM(SUN3X_ESP_BASE, 0x40),
	DEFINE_RES_MEM(SUN3X_ESP_DMA, 0x10),
	DEFINE_RES_IRQ(IRQ_AUTO_2),
};

static int __init sun3x_platform_init(void)
{
	struct platform_device *pdev;

	if (idprom->id_machtype != (SM_SUN3X | SM_3_80))
		return 0;

	platform_device_register_simple("sun3-bwtwo", -1,
		sun3x_bwtwo_rsrc, ARRAY_SIZE(sun3x_bwtwo_rsrc));

	pdev = platform_device_alloc("sun3x_esp", -1);
	if (!pdev)
		return 0;
	/* the DMA API wants a mask; the I/O mapper reaches all of memory */
	pdev->dev.coherent_dma_mask = DMA_BIT_MASK(32);
	pdev->dev.dma_mask = &pdev->dev.coherent_dma_mask;
	if (platform_device_add_resources(pdev, sun3x_esp_rsrc,
					  ARRAY_SIZE(sun3x_esp_rsrc)) ||
	    platform_device_add(pdev))
		platform_device_put(pdev);
	return 0;
}

arch_initcall(sun3x_platform_init);

#endif
