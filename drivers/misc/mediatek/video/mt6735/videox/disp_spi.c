// SPDX-License-Identifier: GPL-2.0
/*
 * SPI Display Framebuffer Bridge for Q-Tel Q1 (k37m_m01c / GC9307 QVGA SPI)
 *
 * Captures composited RGB565 frames from OVL0 via WDMA0 memout, performs
 * RGB565 -> byte-swapped BGR565 conversion, and streams frames over SPI0
 * at 64 MHz DMA while driving GPIO 67 as the LCD DC/RS line.
 */

#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <uapi/linux/sched/types.h>

#include <mt-plat/mt_gpio.h>
#include <mt_spi.h>

#include "disp_spi.h"
#include "mtkfb.h"
#include "primary_display.h"

#define DISP_SPI_SPEED_HZ	64000000

#define DISP_SPI_GPIO_CS	(65 | 0x80000000)
#define DISP_SPI_GPIO_CK	(66 | 0x80000000)
#define DISP_SPI_GPIO_DC	(67 | 0x80000000)
#define DISP_SPI_GPIO_MO	(68 | 0x80000000)

static struct spi_device *g_disp_spi;
static struct mt_chip_conf g_disp_spi_conf;
static struct mt_chip_conf *g_disp_spi_conf_ptr;

static DEFINE_SPINLOCK(g_disp_spi_lock);
static DECLARE_COMPLETION(g_disp_spi_done);
static DECLARE_WAIT_QUEUE_HEAD(disp_trigger_wq);

static int g_disp_trigger_flag;
static u8 *g_disp_fb_buf;
static struct task_struct *g_disp_update_task;
static u8 g_disp_cmd_tx_byte;
static u8 g_disp_data_tx_byte;

void disp_spi_io_enable(int enable)
{
	if (enable) {
		mt_set_gpio_mode(DISP_SPI_GPIO_CS, GPIO_MODE_01);
		mt_set_gpio_mode(DISP_SPI_GPIO_CK, GPIO_MODE_01);
		mt_set_gpio_mode(DISP_SPI_GPIO_MO, GPIO_MODE_01);
		mt_set_gpio_mode(DISP_SPI_GPIO_DC, GPIO_MODE_00);
		mt_set_gpio_dir(DISP_SPI_GPIO_DC, GPIO_DIR_OUT);
	} else {
		mt_set_gpio_mode(DISP_SPI_GPIO_CS, GPIO_MODE_00);
		mt_set_gpio_dir(DISP_SPI_GPIO_CS, GPIO_DIR_IN);
		mt_set_gpio_pull_enable(DISP_SPI_GPIO_CS, GPIO_PULL_DISABLE);

		mt_set_gpio_mode(DISP_SPI_GPIO_CK, GPIO_MODE_00);
		mt_set_gpio_dir(DISP_SPI_GPIO_CK, GPIO_DIR_IN);
		mt_set_gpio_pull_enable(DISP_SPI_GPIO_CK, GPIO_PULL_DISABLE);

		mt_set_gpio_mode(DISP_SPI_GPIO_MO, GPIO_MODE_00);
		mt_set_gpio_dir(DISP_SPI_GPIO_MO, GPIO_DIR_IN);
		mt_set_gpio_pull_enable(DISP_SPI_GPIO_MO, GPIO_PULL_DISABLE);

		mt_set_gpio_mode(DISP_SPI_GPIO_DC, GPIO_MODE_00);
		mt_set_gpio_dir(DISP_SPI_GPIO_DC, GPIO_DIR_IN);
		mt_set_gpio_pull_enable(DISP_SPI_GPIO_DC, GPIO_PULL_DISABLE);
	}
}
EXPORT_SYMBOL(disp_spi_io_enable);

static int disp_spi_single_write(const void *buf, unsigned int len)
{
	struct spi_transfer xfer;
	struct spi_message msg;

	if (!g_disp_spi || !buf || !len)
		return -EINVAL;

	memset(&xfer, 0, sizeof(xfer));
	xfer.tx_buf = buf;
	xfer.len = len;
	xfer.speed_hz = DISP_SPI_SPEED_HZ;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);

	return spi_sync_locked(g_disp_spi, &msg);
}

void disp_send_ctrl_cmd(unsigned char cmd, unsigned int len)
{
	mt_set_gpio_out(DISP_SPI_GPIO_DC, GPIO_OUT_ZERO);
	g_disp_cmd_tx_byte = cmd;
	disp_spi_single_write(&g_disp_cmd_tx_byte, len);
}
EXPORT_SYMBOL(disp_send_ctrl_cmd);

void disp_send_data_cmd(unsigned char data, unsigned int len)
{
	mt_set_gpio_out(DISP_SPI_GPIO_DC, GPIO_OUT_ONE);
	g_disp_data_tx_byte = data;
	disp_spi_single_write(&g_disp_data_tx_byte, len);
}
EXPORT_SYMBOL(disp_send_data_cmd);

static void disp_spi_complete(void *arg)
{
	complete(arg);
}

static void disp_spi_bulk_write(const void *buf, unsigned int len)
{
	struct spi_transfer xfer;
	struct spi_message msg;
	int status;

	if (!buf || !g_disp_spi || !len)
		return;

	memset(&xfer, 0, sizeof(xfer));
	xfer.tx_buf = buf;
	xfer.len = len;
	xfer.speed_hz = DISP_SPI_SPEED_HZ;

	spi_message_init(&msg);
	spi_message_add_tail(&xfer, &msg);
	reinit_completion(&g_disp_spi_done);
	msg.complete = disp_spi_complete;
	msg.context = &g_disp_spi_done;

	spin_lock_irq(&g_disp_spi_lock);
	status = spi_async(g_disp_spi, &msg);
	spin_unlock_irq(&g_disp_spi_lock);

	if (status == 0)
		wait_for_completion_timeout(&g_disp_spi_done,
					    msecs_to_jiffies(500));
}

static int disp_update_kthread(void *data)
{
	struct sched_param param = { .sched_priority = 94 };

	sched_setscheduler(current, SCHED_RR, &param);

	while (!kthread_should_stop()) {
		int width, height, total_pixels, i;
		u16 *pix;

		wait_event_interruptible(disp_trigger_wq,
					 g_disp_trigger_flag != 0 ||
					 kthread_should_stop());
		if (kthread_should_stop())
			break;

		g_disp_trigger_flag = 0;

		if (primary_display_is_sleepd())
			continue;

		if (!g_disp_fb_buf)
			continue;

		if (primary_display_capture_framebuffer_ovl(
				(unsigned long)g_disp_fb_buf,
				MTK_FB_FORMAT_RGB565) < 0)
			continue;

		width = primary_display_get_width();
		height = primary_display_get_height();
		if (width <= 0 || height <= 0)
			continue;

		total_pixels = width * height;
		pix = (u16 *)g_disp_fb_buf;
		for (i = 0; i < total_pixels; i++) {
			u16 v = pix[i];

			/*
			 * WDMA0 captures eRGB565 (R[15:11] G[10:5] B[4:0] LE).
			 * GC9307 over SPI0 (tx_endian=SPI_LENDIAN) expects big-endian
			 * RGB565 bytes (byte0 = R[4:0]|G[5:3], byte1 = G[2:0]|B[4:0]),
			 * which is a pure 16-bit byte swap (matching stock eBGR565 + R/B+byte swap).
			 */
			pix[i] = (u16)((v >> 8) | (v << 8));
		}

		if (g_disp_spi_conf_ptr)
			g_disp_spi_conf_ptr->com_mod = DMA_TRANSFER;

		mt_set_gpio_out(DISP_SPI_GPIO_DC, GPIO_OUT_ONE);
		disp_spi_bulk_write(g_disp_fb_buf, total_pixels * 2);
	}

	return 0;
}

void disp_trigger_update(void)
{
	g_disp_trigger_flag = 1;
	wake_up_interruptible(&disp_trigger_wq);
}
EXPORT_SYMBOL(disp_trigger_update);

void disp_trigger_suspend(void)
{
	g_disp_trigger_flag = 0;
}
EXPORT_SYMBOL(disp_trigger_suspend);

static int disp_spi_probe(struct spi_device *spi)
{
	int ret;
	int width, height, bpp_bytes;
	size_t buf_size;

	if (!spi)
		return -EINVAL;

	spin_lock_init(&g_disp_spi_lock);
	g_disp_spi = spi;

	disp_spi_io_enable(1);

	if (!g_disp_spi_conf_ptr) {
		g_disp_spi_conf.setuptime = 1;
		g_disp_spi_conf.holdtime = 1;
		g_disp_spi_conf.high_time = 1;
		g_disp_spi_conf.low_time = 1;
		g_disp_spi_conf.cs_idletime = 0;
		g_disp_spi_conf.ulthgh_thrsh = 0;
		g_disp_spi_conf.sample_sel = POSEDGE;
		g_disp_spi_conf.cs_pol = ACTIVE_LOW;
		g_disp_spi_conf.cpol = SPI_CPOL_1;
		g_disp_spi_conf.cpha = SPI_CPHA_1;
		g_disp_spi_conf.tx_mlsb = SPI_MSB;
		g_disp_spi_conf.rx_mlsb = SPI_MSB;
		g_disp_spi_conf.tx_endian = SPI_LENDIAN;
		g_disp_spi_conf.rx_endian = SPI_LENDIAN;
		g_disp_spi_conf.com_mod = DMA_TRANSFER;
		g_disp_spi_conf.pause = PAUSE_MODE_DISABLE;
		g_disp_spi_conf.finish_intr = FINISH_INTR_EN;
		g_disp_spi_conf.deassert = DEASSERT_DISABLE;
		g_disp_spi_conf.ulthigh = ULTRA_HIGH_DISABLE;
		g_disp_spi_conf.tckdly = TICK_DLY0;
		g_disp_spi_conf_ptr = &g_disp_spi_conf;
	}

	spi->controller_data = (void *)g_disp_spi_conf_ptr;
	ret = spi_setup(spi);
	if (ret < 0)
		pr_err("disp_spi: spi_setup failed: %d\n", ret);

	init_waitqueue_head(&disp_trigger_wq);

	width = primary_display_get_width();
	height = primary_display_get_height();
	if (width <= 0)
		width = 240;
	if (height <= 0)
		height = 320;

	/* Ensure buffer covers dc_bpp (up to 4 Bpp) for capture_framebuffer_ovl */
	bpp_bytes = primary_display_get_dc_bpp() / 8;
	if (bpp_bytes < 2)
		bpp_bytes = 2;
	buf_size = (size_t)width * height * bpp_bytes + 32;

	g_disp_fb_buf = kmalloc(buf_size, GFP_KERNEL | GFP_DMA);
	if (!g_disp_fb_buf) {
		pr_err("disp_spi: failed to alloc %zu-byte DMA buffer\n", buf_size);
		return -ENOMEM;
	}

	g_disp_update_task = kthread_run(disp_update_kthread, NULL,
					 "disp_update_task");
	if (IS_ERR(g_disp_update_task)) {
		pr_err("disp_spi: failed to start disp_update_task\n");
		kfree(g_disp_fb_buf);
		g_disp_fb_buf = NULL;
		return PTR_ERR(g_disp_update_task);
	}

	pr_info("disp_spi: probed %dx%d (buf=%zu bytes, %d Hz)\n",
		width, height, buf_size, DISP_SPI_SPEED_HZ);
	return ret < 0 ? -EINVAL : 0;
}

static int disp_spi_remove(struct spi_device *spi)
{
	if (g_disp_update_task && !IS_ERR(g_disp_update_task)) {
		kthread_stop(g_disp_update_task);
		g_disp_update_task = NULL;
	}
	kfree(g_disp_fb_buf);
	g_disp_fb_buf = NULL;
	g_disp_spi = NULL;
	return 0;
}

static struct spi_board_info spi_disp_board_info[] = {
	{
		.modalias = "SPI_DISP",
		.max_speed_hz = DISP_SPI_SPEED_HZ,
		.bus_num = 0,
		.chip_select = 0,
		.mode = 0,
	},
};

static struct spi_driver disp_spi_driver = {
	.driver = {
		.name = "SPI_DISP",
		.owner = THIS_MODULE,
	},
	.probe = disp_spi_probe,
	.remove = disp_spi_remove,
};

int disp_drv_init(void)
{
	int ret;

	spi_register_board_info(spi_disp_board_info,
				ARRAY_SIZE(spi_disp_board_info));
	ret = spi_register_driver(&disp_spi_driver);
	if (ret < 0) {
		pr_err("disp_spi: spi_register_driver failed: %d\n", ret);
		return -ENODEV;
	}
	return 0;
}
EXPORT_SYMBOL(disp_drv_init);
