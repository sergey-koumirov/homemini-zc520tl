// SPDX-License-Identifier: GPL-2.0
/*
 * Sleep and wake of the screen the bootloader left running, on MediaTek MT6735-family chips.
 *
 * Where the picture path has no display driver in use, the picture is the bootloader's and
 * nothing can switch it off. This driver stops and restarts that picture in order: the stream
 * ends, the panel is sent to sleep, the link's clock generator and the path's clocks go off;
 * waking runs the same steps backwards. Nothing is set up anew: every register gets back the
 * value it had. The steps follow MediaTek's 3.18 vendor code (ddp_dsi_power_off() and
 * ddp_dsi_power_on() in drivers/misc/mediatek/video/mt6735/ddp_dsi.c); the four panel commands
 * are the standard ones.
 *
 * A register of the picture block must not be touched while its clock is off: the access never
 * returns and hangs the core. So the link is touched only while its clocks are open, and the
 * clocks' source (VENCPLL) is left running: with it the clock switches themselves always answer.
 * The switches are closed directly, not through the clock framework: there the picture's own
 * driver (simpledrm) holds them open for good.
 *
 * The screen's light is another device (the display's PWM block), but it takes a change only
 * while the picture runs: put to sleep right after "light off", the screen stayed lit. So the
 * picture runs a moment longer before it is stopped, and the light's two clock switches are
 * left alone, as in the vendor's code.
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/lcd.h>
#include <linux/mfd/syscon.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <video/mipi_display.h>

/* the link (DSI) */
#define DSI_START			0x000
#define DSI_INTSTA			0x00c
#define  DSI_CMD_DONE			BIT(1)
#define  DSI_BUSY			BIT(31)
#define DSI_MODE_CTRL			0x014
#define  DSI_MODE_MASK			GENMASK(1, 0)	/* zero: commands, else a running stream */
#define DSI_CMDQ_SIZE			0x060
#define DSI_PHY_LCCON			0x104
#define  DSI_LC_HS_TX_EN		BIT(0)
#define DSI_CMDQ0			0x200
/* a short command without a parameter, sent in slow signalling */
#define  DSI_CMDQ_SHORT(cmd)		(MIPI_DSI_DCS_SHORT_WRITE << 8 | (cmd) << 16)

/* the link's clock generator (MIPI TX) */
#define MIPITX_PLL_CON0			0x050
#define  MIPITX_PLL_EN			BIT(0)
#define MIPITX_PLL_PWR			0x068
#define  MIPITX_PLL_PWR_ON		BIT(0)
#define  MIPITX_PLL_ISO_EN		BIT(1)

/* the picture path's clock switches: a set bit is a closed switch */
#define MMSYS_CG_CON0			0x100
#define MMSYS_CG_SET0			0x104
#define MMSYS_CG_CLR0			0x108
#define MMSYS_CG_CON1			0x110
#define MMSYS_CG_SET1			0x114
#define MMSYS_CG_CLR1			0x118
#define  MMSYS_CG1_LIGHT		GENMASK(1, 0)
#define  MMSYS_CG1_DSI			GENMASK(3, 2)

struct mt6735_screen {
	struct device *dev;
	void __iomem *dsi;
	void __iomem *tx;
	struct regmap *mmsys;
	/* the switch is reached two ways: its own file, and the picture layer when it blanks */
	struct mutex lock;
	bool asleep;
	/* what the running picture had, put back at waking */
	u32 mode, lccon, pll, cg0, cg1;
};

static void mt6735_screen_command(struct mt6735_screen *s, u8 cmd, unsigned int pause_ms)
{
	u32 sta;

	writel(DSI_CMDQ_SHORT(cmd), s->dsi + DSI_CMDQ0);
	writel(1, s->dsi + DSI_CMDQ_SIZE);
	writel(0, s->dsi + DSI_INTSTA);
	writel(0, s->dsi + DSI_START);
	writel(1, s->dsi + DSI_START);
	if (readl_poll_timeout(s->dsi + DSI_INTSTA, sta, sta & DSI_CMD_DONE, 100, 200000))
		dev_warn(s->dev, "panel command %02x was not confirmed\n", cmd);
	writel(0, s->dsi + DSI_START);
	msleep(pause_ms);
}

static int mt6735_screen_sleep(struct mt6735_screen *s)
{
	u32 val;

	regmap_read(s->mmsys, MMSYS_CG_CON0, &s->cg0);
	regmap_read(s->mmsys, MMSYS_CG_CON1, &s->cg1);
	if (s->cg1 & MMSYS_CG1_DSI) {
		dev_err(s->dev, "the link's clocks are off: no picture is running\n");
		return -EIO;
	}
	/* not this driver's to close */
	s->cg1 |= MMSYS_CG1_LIGHT;
	/* a change of the light just ordered still has to land: 0.1 s was enough, none was not */
	msleep(100);

	s->mode = readl(s->dsi + DSI_MODE_CTRL);
	s->lccon = readl(s->dsi + DSI_PHY_LCCON);
	s->pll = readl(s->tx + MIPITX_PLL_CON0);

	/* the stream ends with the frame under way */
	writel(s->mode & ~DSI_MODE_MASK, s->dsi + DSI_MODE_CTRL);
	if (readl_poll_timeout(s->dsi + DSI_INTSTA, val, !(val & DSI_BUSY), 100, 200000))
		dev_warn(s->dev, "the stream did not end\n");
	writel(0, s->dsi + DSI_START);

	/* the panel: picture off, then sleep */
	mt6735_screen_command(s, MIPI_DCS_SET_DISPLAY_OFF, 20);
	mt6735_screen_command(s, MIPI_DCS_ENTER_SLEEP_MODE, 120);

	/* the link's fast clock, then its generator; the wires stay in their idle state */
	writel(s->lccon & ~DSI_LC_HS_TX_EN, s->dsi + DSI_PHY_LCCON);
	usleep_range(2000, 3000);
	writel(s->pll & ~MIPITX_PLL_EN, s->tx + MIPITX_PLL_CON0);
	usleep_range(1000, 2000);
	val = readl(s->tx + MIPITX_PLL_PWR);
	writel((val & ~MIPITX_PLL_PWR_ON) | MIPITX_PLL_ISO_EN, s->tx + MIPITX_PLL_PWR);

	/* the path's clocks: from here on the link must not be touched */
	regmap_write(s->mmsys, MMSYS_CG_SET0, ~s->cg0);
	regmap_write(s->mmsys, MMSYS_CG_SET1, ~s->cg1);

	return 0;
}

static void mt6735_screen_wake(struct mt6735_screen *s)
{
	u32 val;

	regmap_write(s->mmsys, MMSYS_CG_CLR0, ~s->cg0);
	regmap_write(s->mmsys, MMSYS_CG_CLR1, ~s->cg1);
	usleep_range(1000, 2000);

	/* the link's clock generator: power, out of isolation, running; then the fast clock */
	val = readl(s->tx + MIPITX_PLL_PWR);
	writel(val | MIPITX_PLL_PWR_ON, s->tx + MIPITX_PLL_PWR);
	usleep_range(1000, 2000);
	writel((val | MIPITX_PLL_PWR_ON) & ~MIPITX_PLL_ISO_EN, s->tx + MIPITX_PLL_PWR);
	writel(s->pll, s->tx + MIPITX_PLL_CON0);
	usleep_range(5000, 6000);
	writel(s->lccon, s->dsi + DSI_PHY_LCCON);
	usleep_range(2000, 3000);

	/* the panel: wake, then picture on */
	mt6735_screen_command(s, MIPI_DCS_EXIT_SLEEP_MODE, 120);
	mt6735_screen_command(s, MIPI_DCS_SET_DISPLAY_ON, 20);

	/* the stream */
	writel(s->mode, s->dsi + DSI_MODE_CTRL);
	writel(0, s->dsi + DSI_START);
	writel(1, s->dsi + DSI_START);
}

static int mt6735_screen_set_power(struct lcd_device *ld, int power)
{
	struct mt6735_screen *s = lcd_get_data(ld);
	bool sleep = power != LCD_POWER_ON;
	int ret = 0;

	guard(mutex)(&s->lock);
	if (sleep == s->asleep)
		return 0;
	if (sleep)
		ret = mt6735_screen_sleep(s);
	else
		mt6735_screen_wake(s);
	if (!ret)
		s->asleep = sleep;

	return ret;
}

static int mt6735_screen_get_power(struct lcd_device *ld)
{
	struct mt6735_screen *s = lcd_get_data(ld);

	return s->asleep ? LCD_POWER_OFF : LCD_POWER_ON;
}

static const struct lcd_ops mt6735_screen_ops = {
	.set_power = mt6735_screen_set_power,
	.get_power = mt6735_screen_get_power,
};

static int mt6735_screen_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mt6735_screen *s;
	struct device_node *mmsys;
	int ret;

	s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	s->dev = dev;
	ret = devm_mutex_init(dev, &s->lock);
	if (ret)
		return ret;

	s->dsi = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(s->dsi))
		return PTR_ERR(s->dsi);
	s->tx = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(s->tx))
		return PTR_ERR(s->tx);

	mmsys = of_parse_phandle(dev->of_node, "mediatek,mmsys", 0);
	s->mmsys = device_node_to_regmap(mmsys);
	of_node_put(mmsys);
	if (IS_ERR(s->mmsys))
		return dev_err_probe(dev, PTR_ERR(s->mmsys), "no clock switches\n");

	return PTR_ERR_OR_ZERO(devm_lcd_device_register(dev, "mt6735-screen", dev, s,
							&mt6735_screen_ops));
}

static const struct of_device_id mt6735_screen_of_match[] = {
	{ .compatible = "mediatek,mt6735-screen-sleep" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6735_screen_of_match);

static struct platform_driver mt6735_screen_driver = {
	.driver = {
		.name = "mt6735-screen",
		.of_match_table = mt6735_screen_of_match,
	},
	.probe = mt6735_screen_probe,
};
module_platform_driver(mt6735_screen_driver);

MODULE_DESCRIPTION("MediaTek MT6735 sleep and wake of the bootloader's screen");
MODULE_LICENSE("GPL");
