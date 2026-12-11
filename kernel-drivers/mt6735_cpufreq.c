// SPDX-License-Identifier: GPL-2.0
/*
 * Processor speed for the MediaTek MT6735/MT6737 family, in three steps of the clock's divider.
 *
 * The bootloader leaves the cores at 819 MHz, which is taken as given: the clock's source is not
 * retuned. The divider gives a half and a quarter of it, and each step has the voltage of
 * MediaTek's 3.18 vendor table for the next speed above (mt_cpufreq.c, the 1.45 GHz grade).
 * The vendor's code writes the divider on running cores in the same way.
 *
 * The memory supply of the cores does not follow them by itself. It is kept 16 register steps
 * above the cores' supply, as the bootloader and the vendor's code keep it; its values below are
 * in the regulator table's own scale and give the registers 0x60, 0x50 and 0x48.
 *
 * Every in-between state has more voltage than its speed needs: up, the memory's supply, the
 * cores' supply, then the speed; down, the speed first. The supplies move one step of the table
 * at a time, so that the memory's stays within the vendor's 200 mV of the cores'.
 */

#include <linux/bitfield.h>
#include <linux/cpu.h>
#include <linux/cpufreq.h>
#include <linux/delay.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>

#define INFRA_TOP_CKDIV1	0x08
#define  CKDIV1_CPU		GENMASK(4, 0)

struct mt6735_step {
	unsigned int sel;	/* the vendor's divider codes */
	int proc_uv;
	int sram_uv;
};

static const struct mt6735_step mt6735_steps[] = {
	{ 8, 1100000, 1300000 },
	{ 10, 1000000, 1200000 },
	{ 11, 950000, 1150000 },
};

static struct cpufreq_frequency_table mt6735_freq_table[] = {
	{ 0, 0, 819000 },
	{ 0, 1, 409500 },
	{ 0, 2, 204750 },
	{ 0, 0, CPUFREQ_TABLE_END },
};

static struct regmap *mt6735_infra;
static struct regulator *mt6735_proc, *mt6735_sram;
static unsigned int mt6735_volt;	/* the step the supplies stand at */

static unsigned int mt6735_cpufreq_get(unsigned int cpu)
{
	unsigned int val, i;

	if (regmap_read(mt6735_infra, INFRA_TOP_CKDIV1, &val))
		return 0;
	/* the bootloader's zero is full speed as well */
	for (i = 1; i < ARRAY_SIZE(mt6735_steps); i++)
		if (FIELD_GET(CKDIV1_CPU, val) == mt6735_steps[i].sel)
			return mt6735_freq_table[i].frequency;
	return mt6735_freq_table[0].frequency;
}

static int mt6735_supplies(unsigned int to)
{
	while (mt6735_volt != to) {
		bool up = to < mt6735_volt;
		const struct mt6735_step *s = &mt6735_steps[up ? mt6735_volt - 1 : mt6735_volt + 1];
		int ret;

		if (up) {
			ret = regulator_set_voltage(mt6735_sram, s->sram_uv, s->sram_uv);
			if (!ret)
				ret = regulator_set_voltage(mt6735_proc, s->proc_uv, s->proc_uv);
		} else {
			ret = regulator_set_voltage(mt6735_proc, s->proc_uv, s->proc_uv);
			if (!ret)
				ret = regulator_set_voltage(mt6735_sram, s->sram_uv, s->sram_uv);
		}
		if (ret)
			return ret;
		mt6735_volt = up ? mt6735_volt - 1 : mt6735_volt + 1;
	}
	return 0;
}

static int mt6735_cpufreq_target(struct cpufreq_policy *policy, unsigned int index)
{
	int ret;

	if (index < mt6735_volt) {
		/* faster: not without its voltage */
		ret = mt6735_supplies(index);
		if (ret)
			return ret;
		/* the vendor's shortest wait after a change of voltage is 25 us */
		usleep_range(50, 100);
	}
	ret = regmap_update_bits(mt6735_infra, INFRA_TOP_CKDIV1, CKDIV1_CPU,
				 mt6735_steps[index].sel);
	if (ret)
		return ret;
	/* slower already: supplies that stay high do no harm */
	if (index > mt6735_volt && mt6735_supplies(index))
		pr_warn_ratelimited("mt6735-cpufreq: the supplies stay above what this speed needs\n");
	return 0;
}

static int mt6735_cpufreq_cpu_init(struct cpufreq_policy *policy)
{
	/* one clock for all cores */
	cpufreq_generic_init(policy, mt6735_freq_table, 500000);
	/* an orderly restart or power-off leaves at full speed and voltage */
	policy->suspend_freq = mt6735_freq_table[0].frequency;
	return 0;
}

static struct cpufreq_driver mt6735_cpufreq_driver = {
	.name = "mt6735-cpufreq",
	.flags = CPUFREQ_NEED_INITIAL_FREQ_CHECK,
	.verify = cpufreq_generic_frequency_table_verify,
	.target_index = mt6735_cpufreq_target,
	.get = mt6735_cpufreq_get,
	.init = mt6735_cpufreq_cpu_init,
	.suspend = cpufreq_generic_suspend,
};

static int mt6735_cpufreq_probe(struct platform_device *pdev)
{
	struct device *cpu = get_cpu_device(0);
	int ret;

	mt6735_infra = syscon_regmap_lookup_by_compatible("mediatek,mt6735-infracfg");
	if (IS_ERR(mt6735_infra))
		return PTR_ERR(mt6735_infra);
	/* a board whose first core names no supplies gets no speed control */
	mt6735_proc = regulator_get_optional(cpu, "proc");
	if (IS_ERR(mt6735_proc))
		return dev_err_probe(&pdev->dev, PTR_ERR(mt6735_proc), "no proc supply\n");
	mt6735_sram = regulator_get_optional(cpu, "sram");
	if (IS_ERR(mt6735_sram)) {
		ret = dev_err_probe(&pdev->dev, PTR_ERR(mt6735_sram), "no sram supply\n");
		goto put_proc;
	}
	/* the fastest step's supplies: the bootloader leaves the memory's higher */
	ret = regulator_set_voltage(mt6735_proc, mt6735_steps[0].proc_uv, mt6735_steps[0].proc_uv);
	if (!ret)
		ret = regulator_set_voltage(mt6735_sram, mt6735_steps[0].sram_uv,
					    mt6735_steps[0].sram_uv);
	if (!ret)
		ret = cpufreq_register_driver(&mt6735_cpufreq_driver);
	if (!ret)
		return 0;
	dev_err(&pdev->dev, "not started: %d\n", ret);
	regulator_put(mt6735_sram);
put_proc:
	regulator_put(mt6735_proc);
	return ret;
}

static struct platform_driver mt6735_cpufreq_platdrv = {
	.driver = {
		.name = "mt6735-cpufreq",
	},
	.probe = mt6735_cpufreq_probe,
};

static int __init mt6735_cpufreq_init(void)
{
	struct platform_device *pdev;
	int ret;

	if (!of_machine_is_compatible("mediatek,mt6735"))
		return -ENODEV;
	ret = platform_driver_register(&mt6735_cpufreq_platdrv);
	if (ret)
		return ret;
	pdev = platform_device_register_simple("mt6735-cpufreq", -1, NULL, 0);
	if (IS_ERR(pdev)) {
		platform_driver_unregister(&mt6735_cpufreq_platdrv);
		return PTR_ERR(pdev);
	}
	return 0;
}
device_initcall(mt6735_cpufreq_init);

MODULE_DESCRIPTION("MediaTek MT6735 processor speed by the clock's divider");
MODULE_LICENSE("GPL");
