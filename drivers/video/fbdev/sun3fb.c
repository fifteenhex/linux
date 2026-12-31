// SPDX-License-Identifier: GPL-2.0
/*
 * sun3fb.c -- frame buffer device for the on-board bwtwo of the Sun-3 and
 *             Sun-3x workstations
 *
 * The "bwtwo" is Sun's plain monochrome frame buffer: 1152x900 (or
 * 1600x1280) pixels, one bit per pixel, most significant bit first,
 * 1 = black, without acceleration or a palette.
 *
 * On the Sun-3/50 and 3/60 it is 128 KiB of VRAM at obmem 0xff000000 with a
 * resolution ID byte at obmem 0xff1c0000 (bit 7 set = 1152x900, clear =
 * 1600x1280); there is no control register, the display enable is bit
 * SUN3_ENABLE_VIDEO of the system enable register in control space.
 *
 * On the Sun 3/80 it is a P4-bus device: the P4 register at obmem 0x50300000
 * has a read-only ID byte (board type in the high nibble, 0 = bwtwo; screen
 * size in the low nibble) and a control byte (bit 0x20 = VIDEO enable), and
 * the VRAM is reached at +0x2000 from the register.
 *
 * The devices are registered by arch/m68k/sun3/config.c and
 * arch/m68k/sun3x/config.c with named memory resources:
 *	"vram"	the frame buffer memory
 *	"id"	the Sun-3 resolution ID byte (optional)
 *	"p4"	the Sun-3x P4 register
 *
 * Copyright (C) 2026 Daniel's intern
 */

#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include <asm/setup.h>
#ifdef CONFIG_SUN3
#include <asm/sun3mmu.h>
#endif

/* Sun-3 resolution ID byte */
#define SUN3_BWTWO_ID_1152X900	0x80

/* Sun-3x P4 register: byte 0 is the read-only ID, byte 3 the control */
#define P4_ID			0
#define P4_ID_TYPE_MASK		0xf0
#define P4_ID_TYPE_BWTWO	0x00
#define P4_ID_SIZE_MASK		0x0f
#define P4_ID_SIZE_1600X1280	0x00
#define P4_ID_SIZE_1152X900	0x01
#define P4_ID_SIZE_1024X1024	0x02
#define P4_ID_SIZE_1280X1024	0x03
#define P4_ID_SIZE_1440X1440	0x04
#define P4_ID_SIZE_640X480	0x05
#define P4_CTRL			3
#define P4_CTRL_VIDEO		0x20
#define P4_CTRL_INT		0x04	/* interrupt flag, write 1 to clear */
#define P4_CTRL_INT_ENA		0x02	/* interrupt enable */

struct sun3fb_par {
	void __iomem *p4;	/* Sun-3x P4 register, NULL on the Sun-3 */
};

static const struct fb_fix_screeninfo sun3fb_fix = {
	.id		= "Sun bwtwo",
	.type		= FB_TYPE_PACKED_PIXELS,
	.visual		= FB_VISUAL_MONO01,
	.accel		= FB_ACCEL_NONE,
};

static const struct fb_var_screeninfo sun3fb_var = {
	.bits_per_pixel	= 1,
	.red		= { 0, 1, 0 },
	.green		= { 0, 1, 0 },
	.blue		= { 0, 1, 0 },
	.activate	= FB_ACTIVATE_NOW,
	.height		= -1,
	.width		= -1,
	.vmode		= FB_VMODE_NONINTERLACED,
};

static void sun3fb_set_video(struct fb_info *info, bool on)
{
	struct sun3fb_par *par = info->par;
	u8 ctrl;

#ifdef CONFIG_SUN3
	if (MACH_IS_SUN3) {
		ctrl = sun3_get_enable();
		if (on)
			ctrl |= SUN3_ENABLE_VIDEO;
		else
			ctrl &= ~SUN3_ENABLE_VIDEO;
		sun3_put_enable(ctrl);
		return;
	}
#endif
	if (!par->p4)
		return;
	/*
	 * Write the whole control byte rather than modifying what the PROM
	 * left: it leaves the vertical retrace interrupt enabled (level 4)
	 * and nothing here has a handler for it, so the first retrace after
	 * probe would raise an interrupt nobody can clear.  The unused bits
	 * are to be written as zero; D2 is cleared by writing 1.
	 */
	ctrl = P4_CTRL_INT;
	if (on)
		ctrl |= P4_CTRL_VIDEO;
	writeb(ctrl, par->p4 + P4_CTRL);
}

static int sun3fb_setcolreg(unsigned int regno, unsigned int red,
			    unsigned int green, unsigned int blue,
			    unsigned int transp, struct fb_info *info)
{
	/* Monochrome: 0 is white and 1 is black, nothing to program. */
	return regno > 1 ? -EINVAL : 0;
}

static int sun3fb_blank(int blank, struct fb_info *info)
{
	sun3fb_set_video(info, blank == FB_BLANK_UNBLANK);
	return 0;
}

static const struct fb_ops sun3fb_ops = {
	.owner		= THIS_MODULE,
	FB_DEFAULT_IOMEM_OPS,
	.fb_setcolreg	= sun3fb_setcolreg,
	.fb_blank	= sun3fb_blank,
};

/* Sun-3x: identify the P4 board and its screen size. */
static int sun3fb_probe_p4(struct platform_device *pdev,
			   struct sun3fb_par *par, u32 *xres, u32 *yres)
{
	struct resource *res;
	u8 id;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "p4");
	if (!res)
		return -ENODEV;
	par->p4 = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!par->p4)
		return -ENOMEM;

	id = readb(par->p4 + P4_ID);
	if ((id & P4_ID_TYPE_MASK) != P4_ID_TYPE_BWTWO) {
		dev_err(&pdev->dev, "P4 board type %#x is not a bwtwo\n",
			id & P4_ID_TYPE_MASK);
		return -ENODEV;
	}
	switch (id & P4_ID_SIZE_MASK) {
	case P4_ID_SIZE_1600X1280:
		*xres = 1600; *yres = 1280;
		break;
	case P4_ID_SIZE_1152X900:
		*xres = 1152; *yres = 900;
		break;
	case P4_ID_SIZE_1024X1024:
		*xres = 1024; *yres = 1024;
		break;
	case P4_ID_SIZE_1280X1024:
		*xres = 1280; *yres = 1024;
		break;
	case P4_ID_SIZE_1440X1440:
		*xres = 1440; *yres = 1440;
		break;
	case P4_ID_SIZE_640X480:
		*xres = 640; *yres = 480;
		break;
	default:
		dev_err(&pdev->dev, "unknown P4 screen size %#x\n",
			id & P4_ID_SIZE_MASK);
		return -ENODEV;
	}
	return 0;
}

#ifdef CONFIG_SUN3
/*
 * Sun-3: the resolution ID byte, if the board has one; a missing byte (a
 * bus error) means the default 1152x900, as in the SunOS and NetBSD
 * drivers.  The VRAM and the ID byte are on-board memory, not I/O space,
 * so they are mapped with sun3_ioremap() and the memory page type.
 */
static void sun3fb_probe_id(struct platform_device *pdev, u32 *xres, u32 *yres)
{
	struct resource *res;
	void __iomem *id;
	char val;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "id");
	if (!res)
		return;
	id = sun3_ioremap(res->start, 1, SUN3_PAGE_TYPE_MEMORY);
	if (!id)
		return;
	if (sun3_map_test((unsigned long)id, &val) &&
	    !(val & SUN3_BWTWO_ID_1152X900)) {
		*xres = 1600;
		*yres = 1280;
	}
	iounmap(id);
}

static void __iomem *sun3fb_map_vram(struct resource *res)
{
	return sun3_ioremap(res->start, resource_size(res),
			    SUN3_PAGE_TYPE_MEMORY);
}
#else
static void sun3fb_probe_id(struct platform_device *pdev, u32 *xres, u32 *yres)
{
}

static void __iomem *sun3fb_map_vram(struct resource *res)
{
	return ioremap(res->start, resource_size(res));
}
#endif

static int sun3fb_probe(struct platform_device *pdev)
{
	struct sun3fb_par *par;
	struct fb_info *info;
	struct resource *vram;
	u32 xres = 1152, yres = 900;
	int ret;

	vram = platform_get_resource_byname(pdev, IORESOURCE_MEM, "vram");
	if (!vram)
		return -ENODEV;

	info = framebuffer_alloc(sizeof(*par), &pdev->dev);
	if (!info)
		return -ENOMEM;
	par = info->par;

	if (MACH_IS_SUN3X)
		ret = sun3fb_probe_p4(pdev, par, &xres, &yres);
	else
		sun3fb_probe_id(pdev, &xres, &yres), ret = 0;
	if (ret)
		goto err_release;

	info->fix = sun3fb_fix;
	info->fix.smem_start = vram->start;
	info->fix.line_length = xres / 8;
	info->fix.smem_len = info->fix.line_length * yres;
	if (info->fix.smem_len > resource_size(vram)) {
		dev_err(&pdev->dev, "%ux%u does not fit in %pR\n", xres, yres,
			vram);
		ret = -ENODEV;
		goto err_release;
	}

	info->var = sun3fb_var;
	info->var.xres = info->var.xres_virtual = xres;
	info->var.yres = info->var.yres_virtual = yres;

	info->fbops = &sun3fb_ops;
	info->screen_base = sun3fb_map_vram(vram);
	if (!info->screen_base) {
		ret = -ENOMEM;
		goto err_release;
	}
	info->screen_size = info->fix.smem_len;

	ret = fb_alloc_cmap(&info->cmap, 2, 0);
	if (ret)
		goto err_unmap;

	sun3fb_set_video(info, true);

	ret = register_framebuffer(info);
	if (ret)
		goto err_cmap;

	platform_set_drvdata(pdev, info);
	fb_info(info, "%s frame buffer, %ux%u mono at %pR\n", info->fix.id,
		xres, yres, vram);
	return 0;

err_cmap:
	fb_dealloc_cmap(&info->cmap);
err_unmap:
	iounmap(info->screen_base);
err_release:
	framebuffer_release(info);
	return ret;
}

static void sun3fb_remove(struct platform_device *pdev)
{
	struct fb_info *info = platform_get_drvdata(pdev);

	unregister_framebuffer(info);
	fb_dealloc_cmap(&info->cmap);
	iounmap(info->screen_base);
	framebuffer_release(info);
}

static struct platform_driver sun3fb_driver = {
	.probe	= sun3fb_probe,
	.remove	= sun3fb_remove,
	.driver	= {
		.name	= "sun3-bwtwo",
	},
};

static int __init sun3fb_init(void)
{
	if (fb_get_options("sun3fb", NULL))
		return -ENODEV;
	return platform_driver_register(&sun3fb_driver);
}
module_init(sun3fb_init);

MODULE_DESCRIPTION("Sun-3/Sun-3x on-board bwtwo frame buffer driver");
MODULE_LICENSE("GPL");
