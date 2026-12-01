// SPDX-License-Identifier: GPL-2.0
/*******************************************************************************
 * Copyright (c) 2020-2024 Shanghai Awinic Technology Co., Ltd. All Rights Reserved
 *******************************************************************************
 * Author        : awinic
 * Date          : 2021-09-09
 * Description   : .C file function description
 * Version       : 1.0
 * Function List :
 ******************************************************************************/
/*
 * FiiO M21: the stock module is driver V1.1.0. It powers the chip from the
 * "awinic,pd_en" GPIO, talks through FiiO's i2c helpers and hands the PD
 * information to the charger driver through a fiio_device
 * ("charger_protocol_fiio module").
 */
/* Standard Linux includes */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <fiio/fiio_i2c.h>
#include <fiio/fiio_device.h>
#include <fiio/charger_protocol_common.h>

/* Driver-specific includes */
#include "aw35615_global.h"
#include "platform_helpers.h"
#include "core.h"
#include "TypeC.h"
#include "aw35615_driver.h"

#define AW35615_DRIVER_VERSION		"V1.1.0"

/* FiiO: name of the GPIO that switches on the 3.3 V supply of the chip */
#define AW_DT_GPIO_3V3_EN		"awinic,pd_en"

/******************************************************************************
 * Driver functions
 ******************************************************************************/
static const struct of_device_id aw35615_dt_match[] = {
	{ .compatible = AW35615_I2C_DEVICETREE_NAME },
	{},
};

static const struct i2c_device_id aw35615_i2c_device_id[] = {
	{ AW35615_I2C_DRIVER_NAME, 0 },
	{}
};
MODULE_DEVICE_TABLE(i2c, aw35615_i2c_device_id);

static void aw35615_init_delay_work(struct work_struct *work);

/* FiiO: charger interface */
static int aw_cc_state(void);
static void aw35615_iic_power_on(void);
static int aw35615_iic_test(void);

static struct charger_protocol_fiio_data aw35615_private_data = {
	.pps_ajust_power = aw_set_apdo,
	.fix_ajust_power = aw_set_pdo,
	.get_cc_state = aw_cc_state,
	.charger_iic_power_on = aw35615_iic_power_on,
	.charger_iic_test = aw35615_iic_test,
	.adapter_power_capability = aw_pdo_set_show,
};

static struct fiio_device_driver charger_protocol_driver = {
	.name = "charger_protocol_fiio module",
	.private_data = &aw35615_private_data,
};

static int aw35615_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	static int cnt;
	struct aw35615_chip *chip;
	struct i2c_adapter *adapter = client->adapter;
	struct device_node *aw_node;
	int ret = 0;

	AW_LOG("enter aw35615_probe\n");

	/* Make sure probe was called on a compatible device */
	if (!of_match_device(aw35615_dt_match, &client->dev)) {
		dev_err(&client->dev,
				"AWINIC  %s - Error: Device tree mismatch!\n", __func__);
		return -EINVAL;
	}

	/* Allocate space for our chip structure (devm_* is managed by the device) */
	chip = devm_kzalloc(&client->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->client = client;
	/* Assign our struct as the client's driverdata */
	i2c_set_clientdata(client, chip);
	aw_node = client->dev.of_node;
	chip->aw35615_private_data = &aw35615_private_data;
	aw35615_SetChip(chip);

	if (!i2c_check_functionality(adapter, I2C_FUNC_SMBUS_I2C_BLOCK)) {
		dev_err(&client->dev,
			"I2C/SMBus block functionality not supported!\n");
		return -ENODEV;
	}

	/* FiiO: power the chip */
	chip->gpio_3v3_en = of_get_named_gpio(aw_node, AW_DT_GPIO_3V3_EN, 0);
	if (!gpio_is_valid(chip->gpio_3v3_en)) {
		dev_err(&chip->client->dev,
			"%s - Error: Could not get named GPIO for gpio_3v3_en! Error code: %d\n",
			__func__, chip->gpio_3v3_en);
	} else {
		ret = gpio_request(chip->gpio_3v3_en, AW_DT_GPIO_3V3_EN);
		if (ret >= 0)
			goto power_on;
		dev_err(&chip->client->dev,
			"%s - Error: Could not request GPIO for gpio_3v3_en! Error code: %d\n",
			__func__, ret);
	}

	/* Verify that our device exists and that it's what we expect */
	while (!aw_IsDeviceValid(chip)) {
		dev_err(&client->dev,
				"AWINIC  %s - Error: Unable to communicate with device!\n",
				__func__);
		if (++cnt > 2) {
			cnt = 0;
			return -EIO;
		}
		dev_err(&client->dev,
				"AWINIC  %s - Error: Failed to power on the aw35615!\n",
				__func__);
power_on:
		ret = gpio_direction_output(chip->gpio_3v3_en, 1);
		if (ret < 0)
			dev_err(&chip->client->dev,
				"%s Error:Could not set GPIO direction to output for gpio_3v3_en!Error code:%d\n",
				__func__, ret);
		msleep(800);
		AW_LOG("gpio_3v3_en value  = %d\n", gpio_get_value(chip->gpio_3v3_en));
	}

	aw35615_SetChip(chip);

	/* Initialize the chip's data members */
	aw_InitChipData();

	aw35615_init_event_handler();

	/* Initialize semaphore*/
	sema_init(&chip->suspend_lock, 1);

	/* Initialize the platform's GPIO pins and IRQ */
	ret = aw_InitializeGPIO();
	if (ret) {
		dev_err(&client->dev,
				"AWINIC  %s - Error: Unable to initialize GPIO!\n", __func__);
		return ret;
	}

	/* Initialize sysfs file accessors */
	aw_Sysfs_Init();

	/* delay init */
	INIT_DELAYED_WORK(&chip->init_delay_work, aw35615_init_delay_work);
	schedule_delayed_work(&chip->init_delay_work, msecs_to_jiffies(3000));

	fiio_device_register(&charger_protocol_driver);

	AW_LOG(" AWINIC Driver loaded successfully!\n");
	return 0;
}

static int aw35615_remove(struct i2c_client *client)
{
	AW_LOG(" Removing aw35615 device!\n");

	fiio_device_unregister(&charger_protocol_driver);
	aw_GPIO_Cleanup();

	AW_LOG(" AW35615 device removed from driver\n");
	return 0;
}

static void aw35615_shutdown(struct i2c_client *client)
{
	AW_U8 reset = 0x01;
	AW_U8 data = 0x40;
	AW_U8 length = 0x01;
	struct aw35615_chip *chip = aw35615_GetChip();

	if (!chip) {
		pr_err("AW35615 shutdown - Chip structure is NULL!\n");
		return;
	}

	core_enable_typec(&chip->port, AW_FALSE);
	/* send a hard reset */
	DeviceWrite(&chip->port, regControl3, length, &data);
	SetStateUnattached(&chip->port);
	aw_GPIO_Cleanup();
	/* keep the cc open status */
	mdelay(5);
	DeviceWrite(&chip->port, regReset, length, &reset);

	AW_LOG("aw35615 device shutdown!\n");
}

static int aw35615_i2c_suspend(struct device *dev)
{
	struct aw35615_chip *chip;
	struct i2c_client *client = to_i2c_client(dev);

	if (client) {
		chip = i2c_get_clientdata(client);
		if (chip)
			down(&chip->suspend_lock);
	}

	AW_LOG("Enter %s \n", __func__);
	return 0;
}

static int aw35615_i2c_resume(struct device *dev)
{
	struct aw35615_chip *chip;
	struct i2c_client *client = to_i2c_client(dev);

	AW_LOG("Enter %s \n", __func__);

	if (client) {
		chip = i2c_get_clientdata(client);
		if (chip)
			up(&chip->suspend_lock);
	}

	aw_InitializeCore();
	AW_LOG("%s:Core is initialized!\n", __func__);
	return 0;
}

static void aw35615_init_delay_work(struct work_struct *work)
{
	struct aw35615_chip *chip = aw35615_GetChip();
	int ret;

	if (!chip)
		return;

	/* Enable interrupts after successful core/GPIO initialization */
	ret = aw_EnableInterrupts();
	if (ret) {
		AW_LOG("Unable to enable interrupts! Error code: %d\n", ret);
		return;
	}

	/* Initialize the core and enable the state machine */
	aw_InitializeCore();

	AW_LOG("Core is initialized!\n");
}

static int aw_cc_state(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return chip->port.CCPin;
}

static void aw35615_iic_power_on(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	if (gpio_is_valid(chip->gpio_3v3_en))
		gpio_direction_output(chip->gpio_3v3_en, 1);
}

static int aw35615_iic_test(void)
{
	struct aw35615_chip *chip = aw35615_GetChip();

	return fiio_i2c_smbus_write_byte_data(chip->client, regReset, 1);
}

static const struct dev_pm_ops aw35615_dev_pm_ops = {
	.suspend = aw35615_i2c_suspend,
	.resume  = aw35615_i2c_resume,
};

static struct i2c_driver aw35615_driver = {
	.driver = {
		.name = AW35615_I2C_DRIVER_NAME,
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(aw35615_dt_match),
		.pm = &aw35615_dev_pm_ops,
	},
	.probe = aw35615_probe,
	.remove = aw35615_remove,
	.shutdown = aw35615_shutdown,
	.id_table = aw35615_i2c_device_id,
};

static int __init aw35615_init(void)
{
	AW_LOG(" Start driver initialization\n");
	AW_LOG("aw35615 driver version %s\n", AW35615_DRIVER_VERSION);
	return i2c_add_driver(&aw35615_driver);
}

static void __exit aw35615_exit(void)
{
	i2c_del_driver(&aw35615_driver);
	AW_LOG(" Driver deleted\n");
}

module_init(aw35615_init);
module_exit(aw35615_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("AWINIC AW35615 Driver");
MODULE_AUTHOR("AWINIC");
