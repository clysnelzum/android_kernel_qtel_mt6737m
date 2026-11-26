// SPDX-License-Identifier: GPL-2.0
/*
 * AW9364 1-Wire Pulse-Control LCD Backlight Driver for Q-Tel Q1 (k37m_m01c)
 *
 * Driven via GPIO 69 pinctrl states "pwm_state_high" / "pwm_state_low".
 * Pulse timing: 3 us LOW / 35 us HIGH, 3 ms LOW for shutdown.
 * Step mapping: step = (255 - level) / 22 + 4 (16-step ring counter).
 */

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>

static struct pinctrl *aw9364_pinctrl;
static struct pinctrl_state *aw9364_pwm_high;
static struct pinctrl_state *aw9364_pwm_low;
static DEFINE_SPINLOCK(aw9364_lock);
static int g_aw9364_prev_step = 0xFFFF;

static void aw9364_gpio_set(int level)
{
	if (IS_ERR_OR_NULL(aw9364_pinctrl)) {
		pr_err("[aw9364] pinctrl not initialized\n");
		return;
	}

	if (level) {
		if (!IS_ERR_OR_NULL(aw9364_pwm_high))
			pinctrl_select_state(aw9364_pinctrl, aw9364_pwm_high);
	} else {
		if (!IS_ERR_OR_NULL(aw9364_pwm_low))
			pinctrl_select_state(aw9364_pinctrl, aw9364_pwm_low);
	}
}

int mt_brightness_set_aw9364(int level)
{
	unsigned long flags;
	int step, pulses, i;

	spin_lock_irqsave(&aw9364_lock, flags);

	if (level <= 0) {
		g_aw9364_prev_step = 0xFFFF;
		aw9364_gpio_set(0);
		mdelay(3);
		spin_unlock_irqrestore(&aw9364_lock, flags);
		return 0;
	}

	if (level > 255)
		level = 255;

	step = (255 - level) / 22 + 4;

	if (step == g_aw9364_prev_step) {
		spin_unlock_irqrestore(&aw9364_lock, flags);
		return 0;
	}

	if (g_aw9364_prev_step == 0xFFFF) {
		aw9364_gpio_set(1);
		udelay(35);
		for (i = 0; i < step; i++) {
			aw9364_gpio_set(0);
			udelay(3);
			aw9364_gpio_set(1);
			udelay(35);
		}
	} else if (step > g_aw9364_prev_step) {
		pulses = step - g_aw9364_prev_step;
		for (i = 0; i < pulses; i++) {
			aw9364_gpio_set(0);
			udelay(3);
			aw9364_gpio_set(1);
			udelay(35);
		}
	} else {
		pulses = (step + 16) - g_aw9364_prev_step;
		for (i = 0; i < pulses; i++) {
			aw9364_gpio_set(0);
			udelay(3);
			aw9364_gpio_set(1);
			udelay(35);
		}
	}

	g_aw9364_prev_step = step;
	spin_unlock_irqrestore(&aw9364_lock, flags);
	return 0;
}
EXPORT_SYMBOL(mt_brightness_set_aw9364);

static int gpio_aw9364_probe(struct platform_device *pdev)
{
	pr_info("aw9364 %s\n", __func__);

	aw9364_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(aw9364_pinctrl)) {
		pr_err("[aw9364] Cannot find led backlight_pinctrl!\n");
		return 0;
	}

	aw9364_pwm_high = pinctrl_lookup_state(aw9364_pinctrl, "pwm_state_high");
	if (IS_ERR(aw9364_pwm_high)) {
		pr_err("[aw9364] lookup state 'pwm_state_high' failed\n");
		return 0;
	}

	aw9364_pwm_low = pinctrl_lookup_state(aw9364_pinctrl, "pwm_state_low");
	if (IS_ERR(aw9364_pwm_low)) {
		pr_err("[aw9364] lookup state 'pwm_state_low' failed\n");
		return 0;
	}

	return 0;
}

static const struct of_device_id aw9364_of_match[] = {
	{ .compatible = "mediatek,backlightaw9364" },
	{ }
};
MODULE_DEVICE_TABLE(of, aw9364_of_match);

static struct platform_driver aw9364_platform_driver = {
	.probe = gpio_aw9364_probe,
	.driver = {
		.name = "gpio-aw9364",
		.owner = THIS_MODULE,
		.of_match_table = aw9364_of_match,
	},
};

static int __init gpio_aw9364_init(void)
{
	pr_info("aw9364 %s\n", __func__);
	return platform_driver_register(&aw9364_platform_driver);
}

static void __exit gpio_aw9364_exit(void)
{
	platform_driver_unregister(&aw9364_platform_driver);
}

module_init(gpio_aw9364_init);
module_exit(gpio_aw9364_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AW9364 1-wire Backlight Driver");
