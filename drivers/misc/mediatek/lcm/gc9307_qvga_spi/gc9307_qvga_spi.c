// SPDX-License-Identifier: GPL-2.0
/*
 * GC9307 QVGA (240x320) 4-wire SPI LCM Driver for Q-Tel Q1 (k37m_m01c)
 */

#include <linux/kernel.h>
#include <linux/string.h>

#include "lcm_drv.h"
#include "disp_spi.h"

#define FRAME_WIDTH		(240)
#define FRAME_HEIGHT		(320)

#define REGFLAG_END_OF_TABLE	0xAAA
#define REGFLAG_DELAY		0xAAB

static struct LCM_UTIL_FUNCS lcm_util = { 0 };

#define SET_RESET_PIN(v)	(lcm_util.set_reset_pin((v)))
#define MDELAY(n)		(lcm_util.mdelay(n))

struct LCM_setting_table {
	unsigned int cmd;
	unsigned char count;
	unsigned char para_list[64];
};

static struct LCM_setting_table lcm_initialization_setting[] = {
	{0xFE, 0, {} },
	{0xEF, 0, {} },
	{0x36, 1, {0x48} },
	{0x3A, 1, {0x05} },
	{0x21, 0, {} },
	{0x86, 1, {0x98} },
	{0x89, 1, {0x03} },
	{0x8B, 1, {0x84} },
	{0x8D, 1, {0x33} },
	{0x8E, 1, {0x0F} },
	{0xE8, 2, {0x12, 0x00} },
	{0xFF, 1, {0x62} },
	{0x99, 1, {0x3E} },
	{0x9D, 1, {0x4B} },
	{0x98, 1, {0x3E} },
	{0x9C, 1, {0x4B} },
	{0xC3, 1, {0x2F} },
	{0xC4, 1, {0x0B} },
	{0xC9, 1, {0x0A} },
	{0xF0, 6, {0x47, 0x0C, 0x0C, 0x0F, 0x1E, 0x49} },
	{0xF1, 6, {0x59, 0x95, 0x94, 0x28, 0x29, 0xAF} },
	{0xF2, 6, {0x47, 0x0C, 0x0C, 0x0F, 0x1E, 0x49} },
	{0xF3, 6, {0x59, 0x95, 0x94, 0x28, 0x29, 0xAF} },
	{0x35, 1, {0x00} },
	{0x44, 6, {0x00, 0x0A, 0x00, 0x00, 0x00, 0x00} },
	{0x11, 0, {} },
	{REGFLAG_DELAY, 120, {} },
	{0x2A, 4, {0x00, 0x00, 0x00, 0xEF} },
	{0x2B, 4, {0x00, 0x00, 0x01, 0x3F} },
	{0x29, 0, {} },
	{0x2C, 0, {} },
	{REGFLAG_END_OF_TABLE, 0x00, {} }
};

static struct LCM_setting_table lcm_deep_sleep_mode_in_setting[] = {
	{0xFE, 0, {} },
	{0xEF, 0, {} },
	{0x28, 0, {} },
	{REGFLAG_DELAY, 120, {} },
	{0x10, 0, {} },
	{REGFLAG_DELAY, 50, {} },
	{REGFLAG_END_OF_TABLE, 0x00, {} }
};

static void spi_push_table(struct LCM_setting_table *table, unsigned int count)
{
	unsigned int i, j;

	for (i = 0; i < count; i++) {
		unsigned int cmd = table[i].cmd;

		if (cmd == REGFLAG_END_OF_TABLE)
			continue;

		if (cmd == REGFLAG_DELAY) {
			MDELAY(table[i].count);
		} else {
			disp_send_ctrl_cmd((unsigned char)cmd, 1);
			for (j = 0; j < table[i].count; j++)
				disp_send_data_cmd(table[i].para_list[j], 1);
		}
	}
}

static void lcm_set_util_funcs(const struct LCM_UTIL_FUNCS *util)
{
	memcpy(&lcm_util, util, sizeof(struct LCM_UTIL_FUNCS));
}

static void lcm_get_params(struct LCM_PARAMS *params)
{
	memset(params, 0, sizeof(struct LCM_PARAMS));

	params->type = LCM_TYPE_DSI;
	params->width = FRAME_WIDTH;
	params->height = FRAME_HEIGHT;

	params->dbi.te_mode = LCM_DBI_TE_MODE_VSYNC_ONLY;
	params->dbi.te_edge_polarity = LCM_POLARITY_RISING;

	params->dsi.mode = SYNC_PULSE_VDO_MODE;
	params->dsi.LANE_NUM = LCM_TWO_LANE;

	params->dsi.data_format.color_order = LCM_COLOR_ORDER_RGB;
	params->dsi.data_format.trans_seq = LCM_DSI_TRANS_SEQ_MSB_FIRST;
	params->dsi.data_format.padding = LCM_DSI_PADDING_ON_LSB;
	params->dsi.data_format.format = LCM_DSI_FORMAT_RGB565;

	params->dsi.intermediat_buffer_num = 2;
	params->dsi.PS = LCM_PACKED_PS_16BIT_RGB565;
	params->dsi.word_count = FRAME_WIDTH * 3;
	params->dsi.packet_size = 256;

	params->dsi.vertical_sync_active = 4;
	params->dsi.vertical_backporch = 4;
	params->dsi.vertical_frontporch = 8;
	params->dsi.vertical_active_line = FRAME_HEIGHT;

	params->dsi.horizontal_sync_active = 10;
	params->dsi.horizontal_backporch = 12;
	params->dsi.horizontal_frontporch = 52;
	params->dsi.horizontal_active_pixel = FRAME_WIDTH;

	params->dsi.PLL_CLOCK = 30;
}

static void lcm_init(void)
{
	SET_RESET_PIN(1);
	MDELAY(1);
	SET_RESET_PIN(0);
	MDELAY(10);
	SET_RESET_PIN(1);
	MDELAY(10);

	spi_push_table(lcm_initialization_setting,
		       ARRAY_SIZE(lcm_initialization_setting));
}

static void lcm_suspend(void)
{
	spi_push_table(lcm_deep_sleep_mode_in_setting,
		       ARRAY_SIZE(lcm_deep_sleep_mode_in_setting));
}

static void lcm_resume(void)
{
	lcm_init();
}

struct LCM_DRIVER gc9307_qvga_spi_lcm_drv = {
	.name = "gc9307_qvga_spi",
	.set_util_funcs = lcm_set_util_funcs,
	.get_params = lcm_get_params,
	.init = lcm_init,
	.suspend = lcm_suspend,
	.resume = lcm_resume,
};
