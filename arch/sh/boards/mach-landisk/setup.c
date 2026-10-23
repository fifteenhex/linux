// SPDX-License-Identifier: GPL-2.0
/*
 * arch/sh/boards/landisk/setup.c
 *
 * I-O DATA Device, Inc. LANDISK Support.
 *
 * Copyright (C) 2000 Kazumoto Kojima
 * Copyright (C) 2002 Paul Mundt
 * Copylight (C) 2002 Atom Create Engineering Co., Ltd.
 * Copyright (C) 2005-2007 kogiidena
 */
#include <linux/gpio/machine.h>
#include <linux/gpio_keys.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/ioport.h>
#include <linux/leds.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/ata_platform.h>
#include <linux/pm.h>
#include <linux/mm.h>
#include <asm/machvec.h>
#include <mach-landisk/mach/iodata_landisk.h>
#include <asm/io.h>

static void landisk_power_off(void)
{
	__raw_writeb(0x01, PA_SHUTDOWN);
}

static struct resource cf_ide_resources[3];

static struct pata_platform_info pata_info = {
	.ioport_shift	= 1,
};

static struct platform_device cf_ide_device = {
	.name		= "pata_platform",
	.id		= -1,
	.num_resources	= ARRAY_SIZE(cf_ide_resources),
	.resource	= cf_ide_resources,
	.dev		= {
		.platform_data = &pata_info,
	},
};

static struct platform_device rtc_device = {
	.name		= "rs5c313",
	.id		= -1,
};

/*
 * Three of the CPLD's bytes are a GPIO expander in all but name: one byte of
 * outputs driving the lamps and, on a USL-5P, the buzzer; one byte of inputs
 * reading the push switches. Rather than a driver per function, hand each
 * byte to gpio-mmio and let the generic consumers - leds-gpio, gpio-keys and
 * gpio-beeper - do the rest.
 *
 * The lines are numbered from a fixed base because gpio-keys takes its
 * buttons as numbers in board data, and because a stable number is kinder to
 * anyone poking at them from a shell.
 */
#define LANDISK_GPIO_OUT	0	/* PA_LED: 7 lamps, then the buzzer */
#define LANDISK_GPIO_IN		8	/* PA_STATUS: the push switches */

#define LANDISK_LED_POWER	(LANDISK_GPIO_OUT + 0)
#define LANDISK_LED_BUZZER	(LANDISK_GPIO_OUT + 7)
#define LANDISK_SW_PSW1		(LANDISK_GPIO_IN + 0)
#define LANDISK_SW_PSW3		(LANDISK_GPIO_IN + 1)
#define LANDISK_SW_PSW2		(LANDISK_GPIO_IN + 2)
#define LANDISK_SW_POWER	(LANDISK_GPIO_IN + 4)

static struct resource landisk_gpio_out_resources[] = {
	DEFINE_RES_MEM_NAMED(PA_LED, 1, "dat"),
};

static const struct property_entry landisk_gpio_out_props[] = {
	PROPERTY_ENTRY_STRING("label", "landisk-out"),
	PROPERTY_ENTRY_U32("gpio-mmio,base", LANDISK_GPIO_OUT),
	{ }
};

static struct resource landisk_gpio_in_resources[] = {
	DEFINE_RES_MEM_NAMED(PA_STATUS, 1, "dat"),
};

static const struct property_entry landisk_gpio_in_props[] = {
	PROPERTY_ENTRY_STRING("label", "landisk-in"),
	PROPERTY_ENTRY_U32("gpio-mmio,base", LANDISK_GPIO_IN),
	PROPERTY_ENTRY_BOOL("no-output"),
	{ }
};

/*
 * The lamps. An HDL has the first two and nothing else on the byte; a USL-5P
 * has all seven and the buzzer above them. Named as they were when this was
 * a driver of its own, so that anything already pointing a trigger at
 * landisk:status still finds it.
 */
static const struct gpio_led landisk_leds[] = {
	{ .name = "landisk:power",  .default_trigger = "default-on", },
	{ .name = "landisk:status", .default_trigger = "heartbeat", },
	{ .name = "landisk:led1",   .default_trigger = "disk-activity", },
	{ .name = "landisk:led2", },
	{ .name = "landisk:led3", },
	{ .name = "landisk:led4", },
	{ .name = "landisk:led5", },
};

static struct gpio_led_platform_data landisk_leds_pdata = {
	.leds		= landisk_leds,
	.num_leds	= 2,		/* raised to 7 on a USL-5P */
};

static struct gpiod_lookup_table landisk_leds_gpios = {
	.dev_id = "leds-gpio",
	.table = {
		GPIO_LOOKUP_IDX("landisk-out", 0, NULL, 0, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 1, NULL, 1, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 2, NULL, 2, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 3, NULL, 3, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 4, NULL, 4, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 5, NULL, 5, GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP_IDX("landisk-out", 6, NULL, 6, GPIO_ACTIVE_HIGH),
		{ },
	},
};

/* The buzzer is bit 7 of the same byte, so it is a GPIO beeper. */
static struct gpiod_lookup_table landisk_beeper_gpios = {
	.dev_id = "gpio-beeper",
	.table = {
		GPIO_LOOKUP("landisk-out", 7, NULL, GPIO_ACTIVE_HIGH),
		{ },
	},
};

/*
 * The push switches, active low, on the bits the board's old push-switch
 * support used. Polled rather than interrupt driven: the switch interrupt is
 * one line shared by all of them and needs the CPLD's own acknowledge
 * register, which is not something a GPIO chip can describe.
 */
static struct gpio_keys_button landisk_buttons[] = {
	{
		.code			= KEY_POWER,
		.gpio			= LANDISK_SW_POWER,
		.active_low		= 1,
		.desc			= "power",
		.type			= EV_KEY,
		.debounce_interval	= 50,
	},
	{
		.code			= KEY_PROG1,
		.gpio			= LANDISK_SW_PSW1,
		.active_low		= 1,
		.desc			= "psw1",
		.type			= EV_KEY,
		.debounce_interval	= 50,
	},
	{
		.code			= KEY_PROG2,
		.gpio			= LANDISK_SW_PSW2,
		.active_low		= 1,
		.desc			= "psw2",
		.type			= EV_KEY,
		.debounce_interval	= 50,
	},
	{
		.code			= KEY_PROG3,
		.gpio			= LANDISK_SW_PSW3,
		.active_low		= 1,
		.desc			= "psw3",
		.type			= EV_KEY,
		.debounce_interval	= 50,
	},
};

static struct gpio_keys_platform_data landisk_buttons_pdata = {
	.buttons	= landisk_buttons,
	.nbuttons	= 1,		/* raised to 4 on a USL-5P */
	.poll_interval	= 100,
	.name		= "landisk-switches",
};

/*
 * Which model this is, asked of the hardware: the five extra lamps and the
 * buzzer are only wired on a USL-5P, and a bit that is not wired does not
 * read back. I-O DATA's own driver probed it exactly this way.
 */
static bool __init landisk_is_usl5p(void)
{
	u8 orig, back;

	orig = __raw_readb(PA_LED);
	__raw_writeb(0x40, PA_LED);
	back = __raw_readb(PA_LED);
	__raw_writeb(orig, PA_LED);

	return back == 0x40;
}

static struct platform_device *landisk_devices[] __initdata = {
	&cf_ide_device,
	&rtc_device,
};

static int __init landisk_devices_setup(void)
{
	pgprot_t prot;
	unsigned long paddrbase;
	void *cf_ide_base;
	bool usl5p;
	int ret;

	/* open I/O area window */
	paddrbase = virt_to_phys((void *)PA_AREA5_IO);
	prot = PAGE_KERNEL_PCC(1, _PAGE_PCC_IO16);
	cf_ide_base = ioremap_prot(paddrbase, PAGE_SIZE, prot);
	if (!cf_ide_base) {
		printk("allocate_cf_area : can't open CF I/O window!\n");
		return -ENOMEM;
	}

	/* IDE cmd address : 0x1f0-0x1f7 and 0x3f6 */
	cf_ide_resources[0].start = (unsigned long)cf_ide_base + 0x40;
	cf_ide_resources[0].end   = (unsigned long)cf_ide_base + 0x40 + 0x0f;
	cf_ide_resources[0].flags = IORESOURCE_IO;
	cf_ide_resources[1].start = (unsigned long)cf_ide_base + 0x2c;
	cf_ide_resources[1].end   = (unsigned long)cf_ide_base + 0x2c + 0x03;
	cf_ide_resources[1].flags = IORESOURCE_IO;
	cf_ide_resources[2].start = IRQ_FATA;
	cf_ide_resources[2].flags = IORESOURCE_IRQ;

	ret = platform_add_devices(landisk_devices,
				   ARRAY_SIZE(landisk_devices));
	if (ret)
		return ret;

	usl5p = landisk_is_usl5p();
	pr_info("LANDISK: %s\n", usl5p ? "USL-5P: 7 lamps, a buzzer and 4 "
				 "switches" : "HDL: 2 lamps and a power switch");
	if (usl5p) {
		landisk_leds_pdata.num_leds = ARRAY_SIZE(landisk_leds);
		landisk_buttons_pdata.nbuttons = ARRAY_SIZE(landisk_buttons);
	}

	/*
	 * The two halves of the CPLD's GPIO, then the three generic drivers
	 * over them. The consumers defer until the chips are there, so the
	 * order here is for reading rather than for correctness.
	 */
	platform_device_register_full(&(struct platform_device_info){
		.name = "basic-mmio-gpio", .id = 0,
		.res = landisk_gpio_out_resources,
		.num_res = ARRAY_SIZE(landisk_gpio_out_resources),
		.properties = landisk_gpio_out_props,
	});
	platform_device_register_full(&(struct platform_device_info){
		.name = "basic-mmio-gpio", .id = 1,
		.res = landisk_gpio_in_resources,
		.num_res = ARRAY_SIZE(landisk_gpio_in_resources),
		.properties = landisk_gpio_in_props,
	});

	gpiod_add_lookup_table(&landisk_leds_gpios);
	platform_device_register_data(NULL, "leds-gpio", PLATFORM_DEVID_NONE,
				      &landisk_leds_pdata,
				      sizeof(landisk_leds_pdata));

	platform_device_register_data(NULL, "gpio-keys-polled",
				      PLATFORM_DEVID_NONE,
				      &landisk_buttons_pdata,
				      sizeof(landisk_buttons_pdata));

	if (usl5p) {
		gpiod_add_lookup_table(&landisk_beeper_gpios);
		platform_device_register_simple("gpio-beeper",
						PLATFORM_DEVID_NONE, NULL, 0);
	}

	return 0;
}

device_initcall(landisk_devices_setup);

static void __init landisk_setup(char **cmdline_p)
{
	/* I/O port identity mapping */
	__set_io_port_base(0);

	/* LED ON */
	__raw_writeb(__raw_readb(PA_LED) | 0x03, PA_LED);

	printk(KERN_INFO "I-O DATA DEVICE, INC. \"LANDISK Series\" support.\n");
	pm_power_off = landisk_power_off;
}

/*
 * The Machine Vector
 */
static struct sh_machine_vector mv_landisk __initmv = {
	.mv_name = "LANDISK",
	.mv_setup = landisk_setup,
	.mv_init_irq = init_landisk_IRQ,
};
