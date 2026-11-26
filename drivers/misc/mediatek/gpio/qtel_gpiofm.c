// SPDX-License-Identifier: GPL-2.0
/*
 * FM Antenna Switch GPIO Driver for Q-Tel Q1 (k37m_m01c)
 *
 * Matches "mediatek,gpiofm" (GPIO 2: "fm_state_low" / "fm_state_high").
 * Exposes /dev/gpio-fm (ioctl 0x4101=HIGH, 0x4102=LOW; write count 3/2)
 * and sysfs attribute "fmgpio".
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>

#define FMIO_IOCTL_HIGH		0x4101
#define FMIO_IOCTL_LOW		0x4102

static struct pinctrl *fm_pinctrl;
static struct pinctrl_state *fm_state_high;
static struct pinctrl_state *fm_state_low;

static int fm_major;
static struct class *fm_class;
static struct device *fm_device;

static void fm_gpio_set_data(int enable)
{
	if (IS_ERR_OR_NULL(fm_pinctrl)) {
		pr_err("[gpio-fm] pinctrl not available\n");
		return;
	}

	if (enable) {
		if (!IS_ERR_OR_NULL(fm_state_high))
			pinctrl_select_state(fm_pinctrl, fm_state_high);
	} else {
		if (!IS_ERR_OR_NULL(fm_state_low))
			pinctrl_select_state(fm_pinctrl, fm_state_low);
	}
}

void fm_ant_set(int enable)
{
	fm_gpio_set_data(enable ? 1 : 0);
}
EXPORT_SYMBOL(fm_ant_set);

int fm_gpio_set(int enable)
{
	fm_gpio_set_data(enable ? 1 : 0);
	return 0;
}
EXPORT_SYMBOL(fm_gpio_set);

static ssize_t set_fmgpio(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	int val = 0;

	if (sscanf(buf, "%d", &val) < 1)
		val = 0;

	if (count == 2 || val == 2)
		fm_gpio_set_data(0);
	else if (count == 3 || val == 3)
		fm_gpio_set_data(1);

	return count;
}

static DEVICE_ATTR(fmgpio, 0644, NULL, set_fmgpio);

static struct attribute *gpiofm_attrs[] = {
	&dev_attr_fmgpio.attr,
	NULL,
};

static const struct attribute_group gpiofm_attr_group = {
	.attrs = gpiofm_attrs,
};

static int fmio_fops_open(struct inode *inode, struct file *filp)
{
	return 0;
}

static int fmio_fops_release(struct inode *inode, struct file *filp)
{
	return 0;
}

static ssize_t fmio_fops_read(struct file *filp, char __user *buf,
			      size_t count, loff_t *ppos)
{
	return count;
}

static ssize_t fmio_fops_write(struct file *filp, const char __user *buf,
			       size_t count, loff_t *ppos)
{
	if (count == 3)
		fm_gpio_set_data(1);
	else if (count == 2)
		fm_gpio_set_data(0);

	return count;
}

static long fmio_unlocked_ioctl(struct file *filp, unsigned int cmd,
				unsigned long arg)
{
	switch (cmd) {
	case FMIO_IOCTL_HIGH:
		fm_gpio_set_data(1);
		return 0;
	case FMIO_IOCTL_LOW:
		fm_gpio_set_data(0);
		return 0;
	default:
		pr_err("[gpio-fm] Not supported command: 0x%x\n", cmd);
		return -EINVAL;
	}
}

static const struct file_operations fmio_fops = {
	.owner = THIS_MODULE,
	.open = fmio_fops_open,
	.release = fmio_fops_release,
	.read = fmio_fops_read,
	.write = fmio_fops_write,
	.unlocked_ioctl = fmio_unlocked_ioctl,
};

static int gpio_fm_probe(struct platform_device *pdev)
{
	int ret;

	pr_info("gpio_fm_probe\n");

	ret = sysfs_create_group(&pdev->dev.kobj, &gpiofm_attr_group);
	if (ret)
		pr_err("[gpio-fm] sysfs_create_group failed: %d\n", ret);

	fm_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(fm_pinctrl)) {
		pr_err("[gpio-fm] Cannot find pinctrl!\n");
	} else {
		fm_state_high = pinctrl_lookup_state(fm_pinctrl, "fm_state_high");
		if (IS_ERR(fm_state_high))
			pr_err("[gpio-fm] lookup state 'fm_state_high' failed\n");

		fm_state_low = pinctrl_lookup_state(fm_pinctrl, "fm_state_low");
		if (IS_ERR(fm_state_low))
			pr_err("[gpio-fm] lookup state 'fm_state_low' failed\n");
	}

	fm_major = register_chrdev(0, "gpio-fm", &fmio_fops);
	if (fm_major <= 0) {
		pr_err("[gpio-fm] register_chrdev failed: %d\n", fm_major);
		return 0;
	}

	fm_class = class_create(THIS_MODULE, "gpio-fm");
	if (IS_ERR(fm_class)) {
		pr_err("[gpio-fm] class_create failed\n");
		unregister_chrdev(fm_major, "gpio-fm");
		return -1;
	}

	fm_device = device_create(fm_class, NULL, MKDEV(fm_major, 0),
				  NULL, "gpio-fm");
	if (IS_ERR_OR_NULL(fm_device)) {
		pr_err("[gpio-fm] device_create failed\n");
		class_destroy(fm_class);
		unregister_chrdev(fm_major, "gpio-fm");
		return -1;
	}

	return 0;
}

static int gpio_fm_remove(struct platform_device *pdev)
{
	fm_gpio_set_data(0);
	if (fm_class && !IS_ERR(fm_class)) {
		device_destroy(fm_class, MKDEV(fm_major, 0));
		class_destroy(fm_class);
	}
	if (fm_major > 0)
		unregister_chrdev(fm_major, "gpio-fm");
	return 0;
}

static const struct of_device_id gpiofm_of_match[] = {
	{ .compatible = "mediatek,gpiofm" },
	{ }
};
MODULE_DEVICE_TABLE(of, gpiofm_of_match);

static struct platform_driver gpio_fm_driver = {
	.probe = gpio_fm_probe,
	.remove = gpio_fm_remove,
	.driver = {
		.name = "gpio-fm",
		.owner = THIS_MODULE,
		.of_match_table = gpiofm_of_match,
	},
};

static int __init gpio_fm_init(void)
{
	return platform_driver_register(&gpio_fm_driver);
}

static void __exit gpio_fm_exit(void)
{
	platform_driver_unregister(&gpio_fm_driver);
}

module_init(gpio_fm_init);
module_exit(gpio_fm_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("FM Antenna Switch GPIO Driver");
