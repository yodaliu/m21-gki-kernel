// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020-2024 Shanghai Awinic Technology Co., Ltd. All Rights Reserved
 *
 * Platform layer of the AW35615 driver (GPIO, I2C, timers, sysfs, core events).
 * The FiiO M21 stock module (driver V1.1.0) uses the single global chip, an
 * hrtimer state machine timer and FiiO's i2c and notifier helpers; this file
 * follows it.
 */
#include <linux/kernel.h>
#include <linux/stat.h>
#include <linux/types.h>
#include <linux/i2c.h>
#include <linux/timekeeping.h>
#include <linux/errno.h>
#include <linux/hrtimer.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/pm_wakeup.h>
#include <fiio/fiio_i2c.h>
#include <fiio/fiio_notify.h>
#include "aw35615_global.h"
#include "core.h"
#include "platform_helpers.h"
#include "PD_Types.h"
#include "TypeC_Types.h"
#include "sysfs_header.h"

/* Name of the INT_N interrupt in the Device Tree */
const char *AW_DT_INTERRUPT_INTN = "aw_interrupt_int_n";
/* Name of the Int_N GPIO pin in the Device Tree */
#define AW_DT_GPIO_INTN			"awinic,int_n"

#define AW_I2C_RETRIES			(5)

const AW_U8 aw35615_reg_access[AW35615_REG_MAX] = {
	[regDeviceID] = (REG_RD_ACCESS),
	[regSwitches0] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regSwitches1] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regMeasure] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regSlice] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl0] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl1] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl2] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl3] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regMask] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regPower] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regReset] = (REG_WR_ACCESS),
	[regOCPreg] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regMaska] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regMaskb] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl4] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regControl5] = (REG_RD_ACCESS | REG_WR_ACCESS),
	[regVdl] = (REG_RD_ACCESS),
	[regVdh] = (REG_RD_ACCESS),
	[regStatus0a] = (REG_RD_ACCESS),
	[regStatus1a] = (REG_RD_ACCESS),
	[regInterrupta] = (REG_RD_ACCESS),
	[regInterruptb] = (REG_RD_ACCESS),
	[regStatus0] = (REG_RD_ACCESS),
	[regStatus1] = (REG_RD_ACCESS),
	[regInterrupt] = (REG_RD_ACCESS),
	[regFIFO] = (REG_RD_ACCESS | REG_WR_ACCESS),
};

/* Internal forward declarations */
static irqreturn_t _aw_isr_intn(AW_S32 irq, void *dev_id);
static void work_function(struct work_struct *work);
static enum hrtimer_restart aw_sm_timer_callback(struct hrtimer *timer);

/*****************************************************************************/
/************************        Role swap requests       ********************/
/*****************************************************************************/
AW_BOOL aw_request_pr_swap(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		AW_INFO("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return AW_FALSE;
	}

	AW_INFO("enter\n");

	chip->port.USBPDTxFlag = AW_TRUE;
	chip->port.PDTransmitHeader.word = CMTPR_Swap;

	if (!chip->queued && (chip->port.PolicyState == peSinkReady ||
			chip->port.PolicyState == peSourceReady)) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
		AW_INFO("queue_work --> send pd message type CMTDR_Swap\n");
		return AW_TRUE;
	}

	return AW_FALSE;
}
EXPORT_SYMBOL(aw_request_pr_swap);

AW_BOOL aw_request_dr_swap(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		AW_INFO("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return AW_FALSE;
	}

	AW_INFO("enter\n");

	chip->port.USBPDTxFlag = AW_TRUE;
	chip->port.PDTransmitHeader.word = CMTDR_Swap;

	if (!chip->queued && (chip->port.PolicyState == peSinkReady ||
			chip->port.PolicyState == peSourceReady)) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
		AW_INFO("queue_work --> send pd message type CMTDR_Swap\n");
		return AW_TRUE;
	}

	return AW_FALSE;
}
EXPORT_SYMBOL(aw_request_dr_swap);

/*****************************************************************************/
/************************        GPIO Interface         **********************/
/*****************************************************************************/
AW_S32 aw_InitializeGPIO(void)
{
	AW_S32 ret = 0;
	struct device_node *node;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return -ENOMEM;
	}

	node = chip->client->dev.of_node;

	chip->aw35615_wakelock = wakeup_source_create("aw35615wakelock");
	wakeup_source_add(chip->aw35615_wakelock);

	/* Get our device tree node */
	chip->gpio_IntN = of_get_named_gpio(node, AW_DT_GPIO_INTN, 0);
	if (!gpio_is_valid(chip->gpio_IntN)) {
		dev_err(&chip->client->dev,
			"%s - Error: Could not get named GPIO for Int_N! Error code: %d\n",
			__func__, chip->gpio_IntN);
		return chip->gpio_IntN;
	}

	/* Request our GPIO to reserve it in the system */
	ret = gpio_request(chip->gpio_IntN, AW_DT_GPIO_INTN);
	if (ret < 0) {
		dev_err(&chip->client->dev,
			"%s - Error: Could not request GPIO for Int_N! Error code: %d\n",
			__func__, ret);
		return ret;
	}

	/* Set our GPIO's direction */
	ret = gpio_direction_input(chip->gpio_IntN);
	if (ret < 0) {
		dev_err(&chip->client->dev,
			"%s Error:Could not set GPIO direction to input for Int_N!Error code:%d\n",
			__func__, ret);
		return ret;
	}

	AW_INFO(" INT_N GPIO initialized as pin '%d'\n", chip->gpio_IntN);

	return 0;
}

AW_BOOL aw_GPIO_Get_IntN(void)
{
	AW_S32 ret = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return false;
	}

	/* If your system routes GPIO calls through a queue of some kind, then*/
	/* it may need to be able to sleep. If so, this call must be used.*/
	if (gpio_cansleep(chip->gpio_IntN))
		ret = !gpio_get_value_cansleep(chip->gpio_IntN);
	else
		ret = !gpio_get_value(chip->gpio_IntN); /* Int_N is active low */

	return (ret != 0);
}

void aw_GPIO_Cleanup(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return;
	}

	/* -1 indicates that we don't have an IRQ to free */
	if (gpio_is_valid(chip->gpio_IntN) && chip->gpio_IntN_irq != -1)
		devm_free_irq(&chip->client->dev, chip->gpio_IntN_irq, chip);

	wakeup_source_remove(chip->aw35615_wakelock);
	wakeup_source_destroy(chip->aw35615_wakelock);

	if (gpio_is_valid(chip->gpio_IntN))
		gpio_free(chip->gpio_IntN);
}

/*****************************************************************************/
/************************         I2C Interface         **********************/
/*****************************************************************************/
int DeviceWrite(Port_t *port, AW_U8 reg_addr, AW_U8 length, AW_U8 *buf)
{
	struct aw35615_chip *chip = container_of(port, struct aw35615_chip, port);
	int ret = 0;
	unsigned char *wdbuf;

	wdbuf = kmalloc(length + 1, GFP_KERNEL);
	if (wdbuf == NULL)
		return -ENOMEM;

	wdbuf[0] = reg_addr;
	memcpy(&wdbuf[1], buf, length);

	ret = fiio_i2c_master_send(chip->client, wdbuf, length + 1);
	if (ret < 0)
		pr_err("%s: i2c master send error\n", __func__);

	kfree(wdbuf);

	return ret;
}

int DeviceRead(Port_t *port, AW_U8 reg_addr, AW_U8 length, AW_U8 *buf)
{
	struct aw35615_chip *chip = container_of(port, struct aw35615_chip, port);
	int ret = 0;
	unsigned char *rdbuf = NULL;

	struct i2c_msg msgs[] = {
		{
			.addr = chip->client->addr,
			.flags = 0,
			.len = 1,
			.buf = &reg_addr,
		},
		{
			.addr = chip->client->addr,
			.flags = I2C_M_RD,
			.len = length,
		},
	};

	rdbuf = kmalloc(length, GFP_KERNEL);
	if (rdbuf == NULL)
		return -ENOMEM;

	msgs[1].buf = rdbuf;

	if (!chip->client) {
		pr_err("msg %s i2c client is NULL\n", __func__);
		return -ENODEV;
	}

	ret = fiio_i2c_transfer(chip->client, msgs, ARRAY_SIZE(msgs));
	if (ret < 0)
		pr_err("msg %s i2c read error: %d\n", __func__, ret);

	if (buf != NULL)
		memcpy(buf, rdbuf, length);
	kfree(rdbuf);

	return ret;
}

/*****************************************************************************/
/************************        Timer Interface        **********************/
/*****************************************************************************/

/* Get the max value that we can delay in 10us increments at compile time */
static const AW_U32 MAX_DELAY_10US = (UINT_MAX / 10);
void aw_Delay10us(AW_U32 delay10us)
{
	AW_U32 us = 0;

	if (delay10us > MAX_DELAY_10US) {
		pr_err("%s - Error: Delay of '%u' is too long! Must be less than '%u'.\n",
			__func__, delay10us, MAX_DELAY_10US);
		return;
	}

	/* Convert to microseconds (us) */
	us = delay10us * 10;
	/* Best practice is to use udelay() for < ~10us times */
	if (us <= 10) {
		/* BLOCKING delay for < 10us */
		udelay(us);
	} else if (us < 20000) {
		/* Best practice is to use usleep_range() for 10us-20ms */
		/* Non-blocking sleep for at least the requested time, */
		/* and up to the requested time + 10% */
		usleep_range(us, us + (us / 10));
	} else {
		/* Best practice is to use msleep() for > 20ms */
		/* Convert to ms. Non-blocking, low-precision sleep */
		msleep(us / 1000);
	}
}

void platform_delay_10us(AW_U32 delayCount)
{
	aw_Delay10us(delayCount);
}

AW_BOOL platform_get_device_irq_state(AW_U8 port)
{
	return aw_GPIO_Get_IntN() ? AW_TRUE : AW_FALSE;
}

void platform_set_pps_voltage(AW_U8 port, AW_U32 mv)
{
}

AW_U16 platform_get_pps_voltage(AW_U8 port)
{
	return 0;
}

void platform_set_pps_current(AW_U8 port, AW_U32 ma)
{
}

#ifdef AW_HAVE_DP
AW_BOOL platform_dp_enable_pins(AW_BOOL enable, AW_U32 config)
{
	return 0;
}

void platform_dp_status_update(AW_U32 status)
{
}
#endif

/*****************************************************************************/
/************************        Sysfs Interface        **********************/
/*****************************************************************************/
static ssize_t input_charger_type_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", 0);
}

static ssize_t pdo_set_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();
	ssize_t len = 0;
	int i;

	for (i = 0; i < chip->port.SrcCapsHeaderReceived.NumDataObjects; i++) {
		if (chip->port.SrcCapsReceived[i].PDO.SupplyType == pdoTypeFixed) {
			len +=
				snprintf(buf + len, PAGE_SIZE - len, "Fixed :%dV, %dA",
					chip->port.SrcCapsReceived[i].FPDOSupply.Voltage * 50 / 1000,
					chip->port.SrcCapsReceived[i].FPDOSupply.MaxCurrent * 10 / 1000);
		} else if (chip->port.SrcCapsReceived[i].PDO.SupplyType == pdoTypeAugmented) {
			len +=
				snprintf(buf + len, PAGE_SIZE - len, "Pps   :%d.%dV ~ %dV, %dA",
					chip->port.SrcCapsReceived[i].PPSAPDO.MinVoltage * 100 / 1000,
					chip->port.SrcCapsReceived[i].PPSAPDO.MinVoltage * 100 % 1000 / 100,
					chip->port.SrcCapsReceived[i].PPSAPDO.MaxVoltage * 100 / 1000,
					chip->port.SrcCapsReceived[i].PPSAPDO.MaxCurrent * 50 / 1000);
		}

		if (chip->port.SinkRequest.FVRDO.ObjectPosition == (i + 1))
			len += snprintf(buf + len, PAGE_SIZE - len, " <-\n");
		else
			len += snprintf(buf + len, PAGE_SIZE - len, "\n");
	}

	return len;
}

static ssize_t
pdo_set_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	int obj_num, obj_cur;

	if (sscanf(buf, "%d %d", &obj_num, &obj_cur) == 2) {
		if (obj_num <= 5)
			aw_set_pdo((AW_U16)obj_num, (AW_U16)obj_cur);
		else
			aw_set_apdo((AW_U16)obj_num, (AW_U16)obj_cur);
	}

	return count;
}

AW_BOOL aw_set_pdo(AW_U16 pdo_num, AW_U16 pdo_cur)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		AW_INFO("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return AW_FALSE;
	}

	AW_INFO("Received.NumDataObjects = %d\n",
			chip->port.SrcCapsHeaderReceived.NumDataObjects);

	if ((pdo_num > chip->port.SrcCapsHeaderReceived.NumDataObjects) ||
			(pdo_num == 0) ||
			(chip->port.SrcCapsReceived[pdo_num - 1].PDO.SupplyType == pdoTypeAugmented)) {
		AW_INFO("The selected pdo is not supported\n");
		return AW_FALSE;
	}

	chip->port.USBPDTxFlag = AW_TRUE;
	chip->port.PDTransmitHeader.word = 0;
	chip->port.PDTransmitHeader.MessageType = DMTRequest;
	chip->port.PDTransmitHeader.NumDataObjects = 1;

	chip->port.PDTransmitObjects[0].object = 0;
	chip->port.PDTransmitObjects[0].FVRDO.ObjectPosition = pdo_num;
	chip->port.PDTransmitObjects[0].FVRDO.GiveBack =
		chip->port.PortConfig.SinkGotoMinCompatible;
	chip->port.PDTransmitObjects[0].FVRDO.CapabilityMismatch = AW_FALSE;
	chip->port.PDTransmitObjects[0].FVRDO.USBCommCapable =
		chip->port.PortConfig.SinkUSBCommCapable;
	chip->port.PDTransmitObjects[0].FVRDO.NoUSBSuspend =
		chip->port.PortConfig.SinkUSBSuspendOperation;
	chip->port.PDTransmitObjects[0].FVRDO.UnChnkExtMsgSupport = AW_FALSE;
	chip->port.PDTransmitObjects[0].FVRDO.OpCurrent = pdo_cur / 10;
	chip->port.PDTransmitObjects[0].FVRDO.MinMaxCurrent =
		chip->port.SrcCapsReceived[pdo_num - 1].FPDOSupply.MaxCurrent;

	if ((!chip->queued) && (chip->port.PolicyState == peSinkReady)) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
	}

	return AW_TRUE;
}

AW_BOOL aw_set_apdo(AW_U16 apdo_vol, AW_U16 apdo_cur)
{
	AW_U8 i = 0;
	AW_U8 apdo_num = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		AW_INFO("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return AW_FALSE;
	}

	for (i = chip->port.SrcCapsHeaderReceived.NumDataObjects; i > 0; i--) {
		if (chip->port.SrcCapsReceived[i - 1].PDO.SupplyType == pdoTypeAugmented) {
			if (apdo_cur > chip->port.SrcCapsReceived[i - 1].PPSAPDO.MaxCurrent * 50) {
				AW_INFO("Received.NumDataObjects = %d\n",
						chip->port.SrcCapsHeaderReceived.NumDataObjects);
				AW_INFO("Select the next PPS gear\n");
				return AW_FALSE;
			}
			apdo_num = i;
			break;
		}

		if (i == 1) {
			AW_INFO("Received.NumDataObjects = %d\n",
					chip->port.SrcCapsHeaderReceived.NumDataObjects);
			AW_INFO("The source does not support the PPS function\n");
			return AW_FALSE;
		}
	}

	if (!apdo_num)
		return AW_FALSE;

	chip->port.USBPDTxFlag = AW_TRUE;
	chip->port.PDTransmitHeader.word = 0;
	chip->port.PDTransmitHeader.MessageType = DMTRequest;
	chip->port.PDTransmitHeader.NumDataObjects = 1;

	chip->port.PDTransmitObjects[0].object = 0;
	chip->port.PDTransmitObjects[0].PPSRDO.ObjectPosition = apdo_num;
	chip->port.PDTransmitObjects[0].PPSRDO.CapabilityMismatch = AW_FALSE;
	chip->port.PDTransmitObjects[0].PPSRDO.USBCommCapable =
		chip->port.PortConfig.SinkUSBCommCapable;
	chip->port.PDTransmitObjects[0].PPSRDO.NoUSBSuspend =
		chip->port.PortConfig.SinkUSBSuspendOperation;
	chip->port.PDTransmitObjects[0].PPSRDO.UnChnkExtMsgSupport = AW_FALSE;
	chip->port.PDTransmitObjects[0].PPSRDO.Voltage = apdo_vol / 20;
	chip->port.PDTransmitObjects[0].PPSRDO.OpCurrent = apdo_cur / 50;

	if ((!chip->queued) && (chip->port.PolicyState == peSinkReady)) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
	}

	return AW_TRUE;
}

static ssize_t snk_pref_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.PortConfig.SnkPreferred);
}

static ssize_t
snk_pref_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (buf[0] == '1') {
		chip->port.PortConfig.SnkPreferred = AW_TRUE;
		chip->port.PortConfig.SrcPreferred = AW_FALSE;
	} else if (buf[0] == '0')
		chip->port.PortConfig.SnkPreferred = AW_FALSE;

	return count;
}

static ssize_t src_pref_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.PortConfig.SrcPreferred);
}

static ssize_t
src_pref_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (buf[0] == '1') {
		chip->port.PortConfig.SrcPreferred = AW_TRUE;
		chip->port.PortConfig.SnkPreferred = AW_FALSE;
	} else if (buf[0] == '0')
		chip->port.PortConfig.SrcPreferred = AW_FALSE;

	return count;
}

static ssize_t acc_support_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.PortConfig.audioAccSupport);
}

static ssize_t acc_support_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf, size_t count)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (buf[0] == '1')
		chip->port.PortConfig.audioAccSupport = AW_TRUE;
	else if (buf[0] == '0')
		chip->port.PortConfig.audioAccSupport = AW_FALSE;

	return count;
}

static ssize_t snk_current_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", SINK_GET_Rp_TBL[chip->port.SinkCurrent]);
}

static ssize_t src_current_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.SourceCurrent);
}

static ssize_t
src_current_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct aw35615_chip *chip = aw35615_GetChip();
	int src_cur;

	if (sscanf(buf, "%3d", &src_cur) == 1)
		core_set_advertised_current(&chip->port, src_cur);

	return count;
}

static ssize_t vconn_source_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.IsVCONNSource);
}

static ssize_t pd_specrev_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	int len = 0;

	len = sprintf(buf, "3\n");

	return len;
}

static ssize_t data_role_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", chip->port.PolicyIsDFP == AW_TRUE ? "DFP" : "UFP");
}

static ssize_t pwr_role_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", chip->port.PolicyIsSource == AW_TRUE ? "Source" : "Sink");
}

static ssize_t pe_enabled_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%d\n", chip->port.USBPDEnabled);
}

static ssize_t
pe_enabled_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
	struct aw35615_chip *chip = aw35615_GetChip();
	int enabled;

	if (sscanf(buf, "%1d", &enabled) == 1)
		chip->port.USBPDEnabled = enabled;
	return count;
}

static ssize_t pe_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (chip->port.PolicyState < NUM_PE_STATES)
		return sprintf(buf, "%d %s\n", chip->port.PolicyState,
				PE_STATE_TBL[chip->port.PolicyState]);

	return 0;
}

static ssize_t cc_pin_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n",
			(chip->port.CCPin == CC1) ? "CC1" :
			(chip->port.CCPin == CC2) ? "CC2" : "None");
}

static ssize_t vconn_term_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", CC_TERM_TBL[chip->port.VCONNTerm % NUM_CC_TERMS]);
}

static ssize_t cc_term_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", CC_TERM_TBL[chip->port.CCTerm % NUM_CC_TERMS]);
}

static ssize_t port_type_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return sprintf(buf, "%s\n", PORT_TYPE_TBL[chip->port.PortConfig.PortType]);
}

static ssize_t typec_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (chip->port.ConnState < NUM_TYPEC_STATES)
		return sprintf(buf, "%d %s\n", chip->port.ConnState,
				TYPEC_STATE_TBL[chip->port.ConnState]);

	return 0;
}

/* Reinitialize the AW35615 */
static ssize_t reinitialize_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (chip == NULL)
		return sprintf(buf, "AW35615 Error: Internal chip structure pointer is NULL!\n");

	/* Make sure that we are doing this in a thread-safe manner */
	/* Waits for current IRQ handler to return, then disables it */
	disable_irq(chip->gpio_IntN_irq);

	core_initialize(&chip->port);
	core_enable_typec(&chip->port, AW_TRUE);

	enable_irq(chip->gpio_IntN_irq);

	return sprintf(buf, "AW35615 Reinitialized!\n");
}

static ssize_t aw35615_reg_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	ssize_t len = 0;
	int ret = 0;
	AW_U8 val = 0;
	AW_U8 i = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	for (i = 0; i < AW35615_REG_MAX; i++) {
		if (!(aw35615_reg_access[i] & REG_RD_ACCESS))
			continue;
		ret = DeviceRead(&chip->port, i, 1, &val);
		if (ret < 0) {
			pr_err("error: read register fail\n");
			return len;
		}
		len += snprintf(buf + len, PAGE_SIZE - len,
			"reg[0x%02X]=0x%02X\n", i, val);
	}

	return len;
}

static ssize_t aw35615_reg_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int ret = 0;
	AW_U32 databuf[2] = { 0 };
	AW_U8 reg_addr = 0;
	AW_U8 reg_data = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (sscanf(buf, "%x %x", &databuf[0], &databuf[1]) == 2) {
		reg_addr = (AW_U8)databuf[0];
		reg_data = (AW_U8)databuf[1];
		if (aw35615_reg_access[reg_addr] & REG_WR_ACCESS) {
			ret = DeviceWrite(&chip->port, reg_addr, 1, &reg_data);
			if (ret < 0)
				pr_err("error: write register fail\n");
		} else {
			AW_INFO("no permission to write 0x%04X register\n", reg_addr);
		}
	}

	return count;
}

static DEVICE_ATTR(reg, 0664, aw35615_reg_show, aw35615_reg_store);
static DEVICE_ATTR_RO(reinitialize);
static DEVICE_ATTR_RO(typec_state);
static DEVICE_ATTR_RO(port_type);
static DEVICE_ATTR_RO(cc_term);
static DEVICE_ATTR_RO(vconn_term);
static DEVICE_ATTR_RO(cc_pin);
static DEVICE_ATTR_RO(pe_state);
static DEVICE_ATTR_RW(pe_enabled);
static DEVICE_ATTR_RO(pwr_role);
static DEVICE_ATTR_RO(data_role);
static DEVICE_ATTR_RO(pd_specrev);
static DEVICE_ATTR_RO(vconn_source);
static DEVICE_ATTR_RW(src_current);
static DEVICE_ATTR(sink_current, 0444, snk_current_show, NULL);
static DEVICE_ATTR_RW(acc_support);
static DEVICE_ATTR_RW(src_pref);
static DEVICE_ATTR(sink_pref, 0644, snk_pref_show, snk_pref_store);
static DEVICE_ATTR(pdo_set, 0664, pdo_set_show, pdo_set_store);
static DEVICE_ATTR(input_charger_type, 0664, input_charger_type_show, NULL);

static struct attribute *aw35615_sysfs_attrs[] = {
	&dev_attr_reg.attr,
	&dev_attr_reinitialize.attr,
	&dev_attr_typec_state.attr,
	&dev_attr_port_type.attr,
	&dev_attr_cc_term.attr,
	&dev_attr_vconn_term.attr,
	&dev_attr_cc_pin.attr,
	&dev_attr_pe_state.attr,
	&dev_attr_pe_enabled.attr,
	&dev_attr_pwr_role.attr,
	&dev_attr_data_role.attr,
	&dev_attr_pd_specrev.attr,
	&dev_attr_vconn_source.attr,
	&dev_attr_src_current.attr,
	&dev_attr_sink_current.attr,
	&dev_attr_acc_support.attr,
	&dev_attr_src_pref.attr,
	&dev_attr_sink_pref.attr,
	&dev_attr_pdo_set.attr,
	&dev_attr_input_charger_type.attr,
	NULL
};

static struct attribute_group aw35615_sysfs_attr_grp = {
	.name = "control",
	.attrs = aw35615_sysfs_attrs,
};

void aw_Sysfs_Init(void)
{
	AW_S32 ret = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (chip == NULL) {
		pr_err("%s - Chip structure is null!\n", __func__);
		return;
	}

	/* create attribute group for accessing the AW35615 */
	ret = sysfs_create_group(&chip->client->dev.kobj, &aw35615_sysfs_attr_grp);
	if (ret)
		pr_err("AWINIC %s - Error creating sysfs attributes!\n", __func__);
}

/*****************************************************************************/
/************************        Driver Helpers         **********************/
/*****************************************************************************/
void aw_InitializeCore(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return;
	}

	core_initialize(&chip->port);
	AW_INFO(" Core is initialized!\n");
}

AW_BOOL aw_IsDeviceValid(struct aw35615_chip *chip)
{
	int ret = 0;
	int i;
	AW_U8 val = 0;
	AW_BOOL id_ret = AW_FALSE;

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return id_ret;
	}

	for (i = 0; i <= AW_I2C_RETRIES; i++) {
		/* Read chip id */
		ret = DeviceRead(&chip->port, regDeviceID, 1, &val);
		if (ret < 0) {
			dev_err(&chip->client->dev,
					"%s - I2C error reading chip id Return: '%d'\n",
					__func__, ret);
			usleep_range(2000, 3000);
		} else if ((val >> 4) == 0x9) {
			id_ret = AW_TRUE;
			break;
		}
	}

	AW_INFO("Device check passed chip id = 0x%x id_ret = %d\n", val, id_ret);

	return id_ret;
}

void aw_InitChipData(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (chip == NULL) {
		pr_err("%s - Chip structure is null!\n", __func__);
		return;
	}

	/* DPM Setup */
	DPM_Init(&chip->dpm);
	chip->port.dpm = chip->dpm;
	chip->port.PortID = 0;
	DPM_AddPort(chip->dpm, &chip->port);

	/* GPIO Defaults */
	chip->gpio_IntN = -1;
	chip->gpio_IntN_irq = -1;

	/* I2C Configuration */
	/* Number of times to retry I2C reads and writes */
	chip->numRetriesI2C = RETRIES_I2C;

	/* Worker thread setup */
	INIT_WORK(&chip->sm_worker, work_function);

	chip->queued = AW_FALSE;

	chip->highpri_wq = alloc_workqueue("AWINIC WQ", WQ_HIGHPRI | WQ_UNBOUND, 1);

	if (chip->highpri_wq == NULL) {
		pr_err("%s - Unable to allocate new work queue!\n", __func__);
		return;
	}

	/* HRTimer Setup */
	hrtimer_init(&chip->sm_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	chip->sm_timer.function = aw_sm_timer_callback;
}

/*****************************************************************************/
/**********************      IRQ/Threading Helpers       *********************/
/*****************************************************************************/
static void work_function(struct work_struct *work)
{
	AW_U32 timeout = 0;
	struct aw35615_chip *chip =
		container_of(work, struct aw35615_chip, sm_worker);

	if (!chip) {
		pr_err("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return;
	}

	/* Disable timer while processing */
	aw_StopTimer(&chip->sm_timer);

	__pm_stay_awake(chip->aw35615_wakelock);

	down(&chip->suspend_lock);

	/* Run the state machine */
	core_state_machine(&chip->port);

	/* Double check the interrupt line before exiting */
	if (platform_get_device_irq_state(chip->port.PortID)) {
		queue_work(chip->highpri_wq, &chip->sm_worker);
	} else {
		chip->queued = AW_FALSE;

		/* Scan through the timers to see if we need a timer callback */
		timeout = core_get_next_timeout(&chip->port);
		if (timeout > 0) {
			if (timeout == 1) {
				/* A value of 1 indicates that a timer has expired
				 * or is about to expire and needs further processing.
				 */
				queue_work(chip->highpri_wq, &chip->sm_worker);
			} else {
				/* A non-zero time requires a future timer interrupt */
				aw_StartTimer(&chip->sm_timer, timeout);
			}
		}
	}

	up(&chip->suspend_lock);

	__pm_relax(chip->aw35615_wakelock);
}

static enum hrtimer_restart aw_sm_timer_callback(struct hrtimer *timer)
{
	struct aw35615_chip *chip = container_of(timer, struct aw35615_chip, sm_timer);

	if (!chip) {
		pr_err("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return HRTIMER_NORESTART;
	}

	/* Schedule the process to handle the state machine processing */
	if (!chip->queued) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
	}

	return HRTIMER_NORESTART;
}

AW_S32 aw_EnableInterrupts(void)
{
	AW_S32 ret = 0;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return -ENOMEM;
	}

	/* Set up IRQ for INT_N GPIO */
	ret = gpio_to_irq(chip->gpio_IntN);
	if (ret < 0) {
		dev_err(&chip->client->dev,
			"%s - Error: Unable to request IRQ for INT_N GPIO! Error code: %d\n",
			__func__, ret);
		chip->gpio_IntN_irq = -1;
		aw_GPIO_Cleanup();
		return ret;
	}
	chip->gpio_IntN_irq = ret;
	AW_INFO(" Success: Requested INT_N IRQ: '%d'\n", chip->gpio_IntN_irq);

	/* Use NULL thread_fn as we will be queueing a work function in the handler.
	 * Trigger is active-low, don't handle concurrent interrupts.
	 * devm_* allocation/free handled by system
	 */
	ret = devm_request_threaded_irq(&chip->client->dev, chip->gpio_IntN_irq,
			_aw_isr_intn, NULL, IRQF_ONESHOT | IRQF_TRIGGER_FALLING,
			AW_DT_INTERRUPT_INTN, chip);
	if (ret) {
		dev_err(&chip->client->dev,
		"%s - Error: Unable to request threaded IRQ for INT_N GPIO! Error code: %d\n",
		__func__, ret);
		aw_GPIO_Cleanup();
		return ret;
	}

	enable_irq_wake(chip->gpio_IntN_irq);

	return ret;
}

/*******************************************************************************
 * Function:        _aw_isr_intn
 * Input:           irq - IRQ that was triggered
 *                  dev_id - Ptr to driver data structure
 * Return:          irqreturn_t - IRQ_HANDLED on success, IRQ_NONE on failure
 * Description:     Activates the core
 ********************************************************************************/
static irqreturn_t _aw_isr_intn(AW_S32 irq, void *dev_id)
{
	struct aw35615_chip *chip = dev_id;

	if (!chip) {
		pr_err("AWINIC  %s - Error: Chip structure is NULL!\n", __func__);
		return IRQ_NONE;
	}

	aw_StopTimer(&chip->sm_timer);

	/* Schedule the process to handle the state machine processing */
	if (!chip->queued) {
		chip->queued = AW_TRUE;
		queue_work(chip->highpri_wq, &chip->sm_worker);
	}

	return IRQ_HANDLED;
}

void aw_StartTimer(struct hrtimer *timer, AW_U32 time_ms)
{
	ktime_t ktime;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return;
	}

	/* Set time in (seconds, nanoseconds) */
	ktime = ktime_set(time_ms / 1000, time_ms * 1000000);
	hrtimer_start(timer, ktime, HRTIMER_MODE_REL);
}

void aw_StopTimer(struct hrtimer *timer)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AWINIC  %s - Chip structure is NULL!\n", __func__);
		return;
	}

	hrtimer_cancel(timer);
}

AW_U64 get_system_time_ms(void)
{
	AW_U64 time;

	time = ktime_get_ns();
	return (time / 1000000); /* return ms */
}

/* FiiO: lets the charger driver read the fixed PDOs of the adapter */
void aw_pdo_set_show(int i, AW_U32 *Voltage, AW_U32 *MaxCurrent)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (i >= 0 && i < 8) {
		if (chip->port.SrcCapsReceived[i].PDO.SupplyType == pdoTypeFixed) {
			*Voltage = chip->port.SrcCapsReceived[i].FPDOSupply.Voltage * 50 / 1000;
			*MaxCurrent = chip->port.SrcCapsReceived[i].FPDOSupply.MaxCurrent * 10;
			printk("%s Fixed :%dV, %dmA", __func__,
				chip->port.SrcCapsReceived[i].FPDOSupply.Voltage * 50 / 1000,
				chip->port.SrcCapsReceived[i].FPDOSupply.MaxCurrent * 10);
		}
	} else {
		*Voltage = 0;
		*MaxCurrent = 0;
	}
}

static void snd_dac_report_dac_state(enum dac_event_type type)
{
	struct dac_notify_data notify_data = { 0 };

	notify_data.event = type;
	fiio_notifier_call_chain(notifier_dac, 0, &notify_data);
}

void handle_core_event(AW_U32 event, AW_U8 portId, void *usr_ctx, void *app_ctx)
{
	static int usb_state;
	struct fiio_vbus_charge_detection_data vbus_data = { 0 };
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		AW_INFO("aw35615 - Error: Chip structure is NULL!\n");
		return;
	}

	switch (event) {
	case CC1_ORIENT:
	case CC2_ORIENT:
		AW_INFO("aw35615 :CC Changed=0x%x\n", event);
		if (chip->port.sourceOrSink == SINK) {
			usb_state = 1;
			fiio_notifier_call_chain(notifier_vbus_detection_fiio,
					NOTIFY_EVENT_CHARGER_VBUS_PLUGIN_FIIO, &vbus_data);
			AW_INFO("aw35615 start_usb_peripheral\n");
		} else if (chip->port.sourceOrSink == SOURCE) {
			usb_state = 2;
			AW_INFO("aw35615 start_usb_host\n");
		}
		break;
	case CC_AUDIO_ORIENT:
		AW_INFO("aw35615 :CC_AUDIO_ORIENT\n");
		break;
	case CC_NO_ORIENT:
		AW_INFO("aw35615 CC_NO_ORIENT=0x%x\n", event);
		if (usb_state == 1) {
			usb_state = 0;
			snd_dac_report_dac_state(DAC_MUTE_EVENT);
			fiio_notifier_call_chain(notifier_vbus_detection_fiio,
					NOTIFY_EVENT_CHARGER_VBUS_PLUGOUT_FIIO, &vbus_data);
			AW_INFO("aw35615 - stop_usb_peripheral,event=0x%x,usb_state=%d\n",
					event, usb_state);
		} else if (usb_state == 2) {
			usb_state = 0;
			AW_INFO("aw35615 - stop_usb_host,event=0x%x,usb_state=%d\n",
					event, usb_state);
		}
		break;
	case CC_AUDIO_OPEN:
		AW_INFO("aw35615 CC_AUDIO_OPEN=0x%x\n", event);
		break;
	case PD_NEW_CONTRACT:
		break;
	case PD_STATE_CHANGED:
		if (chip->port.PolicyState == peSinkReady &&
				chip->port.PolicyHasContract == AW_TRUE) {
			AW_INFO("aw35615 req_obj=0x%x, sel_src_caps=0x%x\n",
					chip->port.USBPDContract.FVRDO.ObjectPosition,
				chip->port.SrcCapsReceived[
					chip->port.USBPDContract.FVRDO.ObjectPosition - 1].object);
			if (!chip->aw35615_private_data->pd_type) {
				chip->aw35615_private_data->pd_type = true;
				fiio_notifier_call_chain(notifier_vbus_detection_fiio,
						NOTIFY_EVENT_CHARGER_VBUS_TPYE_PD_FIIO, &vbus_data);
			}
		} else if (chip->port.PolicyState == peSourceReady &&
				chip->port.PolicyHasContract == AW_TRUE) {
			AW_INFO("peSourceReady\n");
		}
		break;
	case PD_NO_CONTRACT:
		AW_INFO("aw35615 :PD_NO_CONTRACT=0x%x, PE_ST=%d\n", event, chip->port.PolicyState);
		chip->aw35615_private_data->pd_type = false;
		break;
	case DATA_ROLE:
		AW_INFO("aw35615 :DATA_ROLE=0x%x\n", event);
		break;
	case POWER_ROLE:
		AW_INFO("aw35615 - POWER_ROLE event=0x%x", event);
		break;
	default:
		AW_INFO("aw35615 - default=0x%x", event);
		break;
	}
}

void aw35615_init_event_handler(void)
{
	/* max observer is 10 */
	register_observer(EVENT_ALL, handle_core_event, NULL);
}
