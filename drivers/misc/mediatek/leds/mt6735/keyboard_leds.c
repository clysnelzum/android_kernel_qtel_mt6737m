// SPDX-License-Identifier: GPL-2.0
/*
 * Keyboard Backlight GPIO Pinctrl Driver for Q-Tel Q1 (k37m_m01c)
 *
 * Matches "mediatek,mt65xx_leds" (GPIO 3: "keyboard-pullhigh"/"keyboard-pulllow").
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>

#include <mt-plat/mtk_boot_common.h>

static struct pinctrl *kb_leds_pinctrl;
static struct pinctrl_state *kb_leds_high;
static struct pinctrl_state *kb_leds_low;

void keyboard_leds_set(int level)
{
	if (IS_ERR_OR_NULL(kb_leds_pinctrl))
		return;

	if (level > 1) {
		if (!IS_ERR_OR_NULL(kb_leds_high))
			pinctrl_select_state(kb_leds_pinctrl, kb_leds_high);
	} else {
		if (!IS_ERR_OR_NULL(kb_leds_low))
			pinctrl_select_state(kb_leds_pinctrl, kb_leds_low);
	}
}
EXPORT_SYMBOL(keyboard_leds_set);

static ssize_t leds_store(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	int val = 0;

	if (sscanf(buf, "%d", &val) != 1)
		return -EINVAL;

	if (IS_ERR_OR_NULL(kb_leds_pinctrl))
		return count;

	if (val == 1 && !IS_ERR_OR_NULL(kb_leds_high))
		pinctrl_select_state(kb_leds_pinctrl, kb_leds_high);
	else if (val == 0 && !IS_ERR_OR_NULL(kb_leds_low))
		pinctrl_select_state(kb_leds_pinctrl, kb_leds_low);

	return count;
}

static DEVICE_ATTR(leds, 0644, NULL, leds_store);

static struct attribute *kb_leds_attrs[] = {
	&dev_attr_leds.attr,
	NULL,
};

static const struct attribute_group kb_leds_attr_group = {
	.attrs = kb_leds_attrs,
};

static int leds_pinctrl_dev_probe(struct platform_device *pdev)
{
	int ret;

	kb_leds_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(kb_leds_pinctrl)) {
		pr_err("[keyboard-leds] Cannot find pinctrl!\n");
		goto create_sysfs;
	}

	kb_leds_high = pinctrl_lookup_state(kb_leds_pinctrl, "keyboard-pullhigh");
	if (IS_ERR(kb_leds_high)) {
		pr_err("[keyboard-leds] Cannot find pinctrl keyboard-pullhigh!\n");
		goto create_sysfs;
	}

	kb_leds_low = pinctrl_lookup_state(kb_leds_pinctrl, "keyboard-pulllow");
	if (IS_ERR(kb_leds_low)) {
		pr_err("[keyboard-leds] Cannot find pinctrl keyboard-pulllow!\n");
		goto create_sysfs;
	}

	if (is_meta_mode())
		pinctrl_select_state(kb_leds_pinctrl, kb_leds_high);

create_sysfs:
	ret = sysfs_create_group(&pdev->dev.kobj, &kb_leds_attr_group);
	if (ret)
		pr_err("[keyboard-leds] sysfs_create_group failed: %d\n", ret);

	return 0;
}

static const struct of_device_id kb_leds_of_match[] = {
	{ .compatible = "mediatek,mt65xx_leds" },
	{ }
};
MODULE_DEVICE_TABLE(of, kb_leds_of_match);

static struct platform_driver kb_leds_driver = {
	.probe = leds_pinctrl_dev_probe,
	.driver = {
		.name = "mt65xx_leds_pinctrl",
		.owner = THIS_MODULE,
		.of_match_table = kb_leds_of_match,
	},
};

static int __init leds_pinctrl_init(void)
{
	return platform_driver_register(&kb_leds_driver);
}

static void __exit leds_pinctrl_exit(void)
{
	platform_driver_unregister(&kb_leds_driver);
}

module_init(leds_pinctrl_init);
module_exit(leds_pinctrl_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Keyboard Backlight GPIO Pinctrl Driver");
