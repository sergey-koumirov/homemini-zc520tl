// SPDX-License-Identifier: GPL-2.0
/*
 * Starting the other processor cores of MediaTek MT6735/MT6737.
 *
 * The firmware's CPU_ON only notes where a core is to start; the kernel has to switch the
 * core's power on afterwards. A plain "psci" start therefore waits for a core that never
 * comes. Steps and values of the power switch follow MediaTek's 3.18 kernel
 * (spm_mtcmos_ctrl_cpu1 and its siblings).
 *
 * Switching a core off is the reverse: the firmware's CPU_OFF only parks the core, and the kernel
 * switches its power off afterwards. The first core is never switched off.
 */
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/printk.h>
#include <asm/cpu_ops.h>
#include <asm/smp_plat.h>

#define SPM_BASE		0x10006000
#define SPM_POWERON_CONFIG_SET	0x000
#define SPM_REG_CONTROL		0x0b160001	/* project code, register control on */
#define SPM_CPU_PWR_CON(nr)	(0x218 + 4 * ((nr) - 1))
#define SPM_CPU_L1_PDN(nr)	(0x264 + 8 * ((nr) - 1))
#define SPM_PWR_STATUS		0x60c
#define SPM_PWR_STATUS_2ND	0x610
#define SPM_STATUS_CPU(nr)	BIT(13 - (nr))
#define SPM_SLEEP_TIMER_STA	0x720
#define SPM_CPU_STANDBYWFI(nr)	BIT(16 + (nr))

#define PWR_RST_B		BIT(0)
#define PWR_ISO			BIT(1)
#define PWR_ON			BIT(2)
#define PWR_ON_2ND		BIT(3)
#define PWR_CLK_DIS		BIT(4)
#define SRAM_CKISO		BIT(5)
#define SRAM_ISOINT_B		BIT(6)
#define L1_PDN			BIT(0)
#define L1_PDN_ACK		BIT(8)

extern const struct cpu_operations cpu_psci_ops;

static void __iomem *spm;

static void spm_bits(u32 reg, u32 set, u32 clear)
{
	writel((readl(spm + reg) & ~clear) | set, spm + reg);
}

static int mt6735_cpu_power_on(unsigned int nr)
{
	u32 con = SPM_CPU_PWR_CON(nr), pdn = SPM_CPU_L1_PDN(nr), sta = SPM_STATUS_CPU(nr), val;
	int ret;

	writel(SPM_REG_CONTROL, spm + SPM_POWERON_CONFIG_SET);
	spm_bits(con, PWR_ON, 0);
	udelay(1);
	spm_bits(con, PWR_ON_2ND, 0);
	ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS, val, val & sta, 10, 20000);
	if (!ret)
		ret = readl_poll_timeout_atomic(spm + SPM_PWR_STATUS_2ND, val, val & sta, 10, 20000);
	if (ret)
		return ret;
	spm_bits(con, 0, PWR_ISO);
	spm_bits(pdn, 0, L1_PDN);
	ret = readl_poll_timeout_atomic(spm + pdn, val, !(val & L1_PDN_ACK), 10, 20000);
	if (ret)
		return ret;
	udelay(1);
	spm_bits(con, SRAM_ISOINT_B, 0);
	spm_bits(con, 0, SRAM_CKISO);
	spm_bits(con, 0, PWR_CLK_DIS);
	spm_bits(con, PWR_RST_B, 0);
	return 0;
}

#ifdef CONFIG_HOTPLUG_CPU
/* Waits until the core has parked itself, then takes its power away */
static int mt6735_cpu_power_off(unsigned int nr)
{
	u32 con = SPM_CPU_PWR_CON(nr), pdn = SPM_CPU_L1_PDN(nr), sta = SPM_STATUS_CPU(nr), val;
	int ret;

	ret = readl_poll_timeout(spm + SPM_SLEEP_TIMER_STA, val, val & SPM_CPU_STANDBYWFI(nr),
				 100, 1000000);
	if (ret)
		return ret;
	writel(SPM_REG_CONTROL, spm + SPM_POWERON_CONFIG_SET);
	spm_bits(con, PWR_ISO, 0);
	spm_bits(con, SRAM_CKISO, 0);
	spm_bits(con, 0, SRAM_ISOINT_B);
	spm_bits(pdn, L1_PDN, 0);
	ret = readl_poll_timeout(spm + pdn, val, val & L1_PDN_ACK, 10, 20000);
	if (ret)
		return ret;
	spm_bits(con, 0, PWR_RST_B);
	spm_bits(con, PWR_CLK_DIS, 0);
	spm_bits(con, 0, PWR_ON);
	spm_bits(con, 0, PWR_ON_2ND);
	ret = readl_poll_timeout(spm + SPM_PWR_STATUS, val, !(val & sta), 10, 20000);
	if (!ret)
		ret = readl_poll_timeout(spm + SPM_PWR_STATUS_2ND, val, !(val & sta), 10, 20000);
	return ret;
}

static bool mt6735_cpu_can_disable(unsigned int cpu)
{
	return cpu && cpu_psci_ops.cpu_can_disable(cpu);
}

static int mt6735_cpu_disable(unsigned int cpu)
{
	return cpu_psci_ops.cpu_disable(cpu);
}

static void mt6735_cpu_die(unsigned int cpu)
{
	cpu_psci_ops.cpu_die(cpu);
}

static int mt6735_cpu_kill(unsigned int cpu)
{
	int ret = mt6735_cpu_power_off(cpu_logical_map(cpu));

	if (ret)
		pr_err("mt6735-smp: CPU%u: the power switch did not go off (%d)\n", cpu, ret);
	return ret;
}
#endif

static int __init mt6735_cpu_init(unsigned int cpu)
{
	return cpu_psci_ops.cpu_init(cpu);
}

static int __init mt6735_cpu_prepare(unsigned int cpu)
{
	if (!spm)
		spm = ioremap(SPM_BASE, 0x1000);
	if (!spm)
		return -ENOMEM;
	return cpu_psci_ops.cpu_prepare(cpu);
}

static int mt6735_cpu_boot(unsigned int cpu)
{
	unsigned int nr = cpu_logical_map(cpu);
	int ret;

	if (nr < 1 || nr > 3)
		return -EINVAL;
	ret = cpu_psci_ops.cpu_boot(cpu);
	if (ret)
		return ret;
	ret = mt6735_cpu_power_on(nr);
	if (ret)
		pr_err("mt6735-smp: CPU%u: the power switch did not answer (%d)\n", cpu, ret);
	return ret;
}

const struct cpu_operations mt6735_smp_ops = {
	.name		= "mediatek,mt6735-smp",
	.cpu_init	= mt6735_cpu_init,
	.cpu_prepare	= mt6735_cpu_prepare,
	.cpu_boot	= mt6735_cpu_boot,
#ifdef CONFIG_HOTPLUG_CPU
	.cpu_can_disable = mt6735_cpu_can_disable,
	.cpu_disable	= mt6735_cpu_disable,
	.cpu_die	= mt6735_cpu_die,
	.cpu_kill	= mt6735_cpu_kill,
#endif
};
