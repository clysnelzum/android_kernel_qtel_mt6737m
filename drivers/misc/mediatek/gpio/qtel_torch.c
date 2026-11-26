// SPDX-License-Identifier: GPL-2.0
/*
 * Torch LED GPIO Pinctrl Driver for Q-Tel Q1 (k37m_m01c)
 *
 * Matches "mediatek,torch" (GPIO 1: "torch-pullhigh" / "torch-pulllow").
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

static struct pinctrl *torch_pinctrl;
static struct pinctrl_state *torch_high;
static struct pinctrl_state *torch_low;

void torch_Enable(void)
{
	if (!IS_ERR_OR_NULL(torch_pinctrl) && !IS_ERR_OR_NULL(torch_high))
		pinctrl_select_state(torch_pinctrl, torch_high);
}
EXPORT_SYMBOL(torch_Enable);

void torch_disable(void)
{
	if (!IS_ERR_OR_NULL(torch_pinctrl) && !IS_ERR_OR_NULL(torch_low))
		pinctrl_select_state(torch_pinctrl, torch_low);
}
EXPORT_SYMBOL(torch_disable);

static ssize_t set_torch(struct device *dev, struct device_attribute *attr,
			 const char *buf, size_t count)
{
	int val = 0;

	if (sscanf(buf, "%d", &val) != 1)
		return -EINVAL;

	if (val == 1)
		torch_Enable();
	else if (val == 0)
		torch_disable();

	return count;
}

static DEVICE_ATTR(torch, 0644, NULL, set_torch);

static struct attribute *torch_attrs[] = {
	&dev_attr_torch.attr,
	NULL,
};

static const struct attribute_group torch_attr_group = {
	.attrs = torch_attrs,
};

static int torch_pinctrl_dev_probe(struct platform_device *pdev)
{
	int ret;

	torch_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(torch_pinctrl)) {
		pr_err("[torch] Cannot find torch pinctrl!\n");
		goto create_sysfs;
	}

	torch_high = pinctrl_lookup_state(torch_pinctrl, "torch-pullhigh");
	if (IS_ERR(torch_high)) {
		pr_err("[torch] Cannot find pinctrl torch-pullhigh!\n");
		goto create_sysfs;
	}

	torch_low = pinctrl_lookup_state(torch_pinctrl, "torch-pulllow");
	if (IS_ERR(torch_low)) {
		pr_err("[torch] Cannot find pinctrl torch-pulllow!\n");
		goto create_sysfs;
	}

	if (is_meta_mode())
		pinctrl_select_state(torch_pinctrl, torch_high);
	else
		pinctrl_select_state(torch_pinctrl, torch_low);

create_sysfs:
	ret = sysfs_create_group(&pdev->dev.kobj, &torch_attr_group);
	if (ret)
		pr_err("[torch] sysfs_create_group failed: %d\n", ret);

	return 0;
}

static const struct of_device_id torch_of_match[] = {
	{ .compatible = "mediatek,torch" },
	{ }
};
MODULE_DEVICE_TABLE(of, torch_of_match);

static struct platform_driver torch_driver = {
	.probe = torch_pinctrl_dev_probe,
	.driver = {
		.name = "torch_pinctrl",
		.owner = THIS_MODULE,
		.of_match_table = torch_of_match,
	},
};

static int __init torch_pinctrl_init(void)
{
	return platform_driver_register(&torch_driver);
}

static void __exit torch_pinctrl_exit(void)
{
	platform_driver_unregister(&torch_driver);
}

module_init(torch_pinctrl_init);
module_exit(torch_pinctrl_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Torch GPIO Pinctrl Driver");
