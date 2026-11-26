/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __DISP_SPI_H__
#define __DISP_SPI_H__

#ifdef CONFIG_MTK_DISP_SPI
int disp_drv_init(void);
void disp_trigger_update(void);
void disp_trigger_suspend(void);
void disp_spi_io_enable(int enable);
void disp_send_ctrl_cmd(unsigned char cmd, unsigned int len);
void disp_send_data_cmd(unsigned char data, unsigned int len);
#else
static inline int disp_drv_init(void) { return 0; }
static inline void disp_trigger_update(void) {}
static inline void disp_trigger_suspend(void) {}
static inline void disp_spi_io_enable(int enable) {}
static inline void disp_send_ctrl_cmd(unsigned char cmd, unsigned int len) {}
static inline void disp_send_data_cmd(unsigned char data, unsigned int len) {}
#endif

#endif /* __DISP_SPI_H__ */
