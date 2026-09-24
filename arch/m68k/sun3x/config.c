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

#include <asm/machdep.h>
#include <asm/irq.h>
#include <asm/sun3xprom.h>
#include <asm/sun3ints.h>
#include <asm/setup.h>
#include <asm/oplib.h>
#include <asm/config.h>
#include <asm/sun3x.h>

#include "time.h"
#include "sun3x.h"
#include "../sun3/sun3.h"

volatile char *clock_va;

void sun3_leds(unsigned char byte)
{

}

/*
 * Early console: channel A of the Z8530 (zs) at SUN3X_ZS1, driven directly
 * through its registers.  In the it_shift==1 layout channel A's control
 * port is at +4 and its data port at +6; the register pointer auto-resets
 * to 0 after every access, so a plain read of the control port returns RR0.
 * The on-board I/O window is transparently mapped by head.S (TT1), so the
 * registers are reachable at their physical addresses once the MMU is on.
 * Used by earlyprintk, like mvme147_scc_write() on the MVME147.
 */
#define SUN3X_ZSA_CTRL		((volatile u8 *)(SUN3X_ZS1 + 4))
#define SUN3X_ZSA_DATA		((volatile u8 *)(SUN3X_ZS1 + 6))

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

