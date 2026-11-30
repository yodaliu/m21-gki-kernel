/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _AW35615_GLOBAL_H_
#define _AW35615_GLOBAL_H_

#include <linux/i2c.h>
#include <linux/hrtimer.h>
#include <linux/semaphore.h>
#include <linux/workqueue.h>
#include "Port.h"
#include "modules/dpm.h"
#include <fiio/charger_protocol_common.h>

#include <linux/pm_wakeup.h>

#ifdef AW_DEBUG
#include <linux/debugfs.h>
#endif // AW_DEBUG

#define TICK_SCALE_TO_MS			(1)
#define AW35615FSlaveAddr			(0x24)
#define AW35615_VENDOR_ID			(0x344f)
#define AW35615_CHIP_ID				(0x91)
#define AW35615P_CHIP_ID			(0x92)
#define AW35615F_CHIP_ID			(0x9a)

struct aw35615_chip {
	struct i2c_client *client;
	struct tcpc_device *tcpc;
	struct tcpc_desc *tcpc_desc;
	AW_BOOL	is_vbus_present;

	struct wakeup_source *aw35615_wakelock;          // Wake lock

	struct semaphore suspend_lock;

	/* Internal config data */
	AW_S32 numRetriesI2C;

	/* GPIO */
	AW_S32 gpio_IntN; /* INT_N GPIO pin */
	AW_S32 gpio_IntN_irq; /* IRQ assigned to INT_N GPIO pin */
	AW_S32 gpio_3v3_en; /* FiiO: 3.3 V enable of the chip */

	/* Threads */
	struct work_struct sm_worker; /* Main state machine actions */
	struct workqueue_struct *highpri_wq;
	struct delayed_work init_delay_work;
	AW_BOOL queued;

	/* Timers */
	struct hrtimer sm_timer;

	/* Port Object */
	Port_t port;
	DevicePolicyPtr_t dpm;
	struct charger_protocol_fiio_data *aw35615_private_data;
};

extern struct aw35615_chip *g_chip;

struct aw35615_chip *aw35615_GetChip(void);         // Getter for the global chip structure
void aw35615_SetChip(struct aw35615_chip *newChip); // Setter for the global chip structure

#endif /* _AW35615_GLOBAL_H_ */

