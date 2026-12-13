// SPDX-License-Identifier: GPL-2.0
/*
 * Touchscreen selection: several touchscreen drivers probe the same slot,
 * and the first one that matches the LCD panel on the command line (or
 * answers a ping) wins.
 */
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/regulator/consumer.h>

#include <fiio/ts_common.h>
#include <fiio/fiio_utils.h>

struct ts_data {
	struct ts_device *device_used;
	bool ready;	/* device_used finished its probe: ts_core may call it */
};

/* FiiO M21 rebuild: static (stock allocated it on first use and never checked the allocation) */
static struct ts_data g_ts;
/*
 * FiiO M21 rebuild: held for reading from ts_core_hold_vaild_tp() until
 * ts_core_release_vaild_tp(), around every call into the touch driver; held
 * for writing while the driver is switched, so a driver's remove waits here
 * for the callbacks already running in it. Stock only cleared the pointer.
 *
 * try_to_ping() only selects a panel (the other drivers then stand back);
 * ts_core reaches it once its probe called ts_core_set_vaild_tp_ready().
 * Stock let ts_core call a panel whose probe was still setting it up.
 * try_to_ping() checks and selects under the write lock in one go: two
 * drivers probing at once cannot both be selected.
 */
static DECLARE_RWSEM(ts_core_users);

struct ts_device *ts_core_hold_vaild_tp(void)
{
	struct ts_device *ts;

	down_read(&ts_core_users);
	ts = g_ts.device_used;
	return ts && g_ts.ready ? ts : NULL;
}
EXPORT_SYMBOL(ts_core_hold_vaild_tp);

void ts_core_release_vaild_tp(void)
{
	up_read(&ts_core_users);
}
EXPORT_SYMBOL(ts_core_release_vaild_tp);

/*
 * FiiO M21 rebuild, for msm_drm: the name is compared and the gesture state
 * read under the lock. Stock msm_drm read them through ts_core's
 * ts_public_data, which it kept after ts_core was unloaded, and used the
 * name after the panel module could be gone. Exported functions also make an
 * msm_drm that needs them refuse an older fiio_primary_modules at load time.
 */
bool ts_core_vaild_tp_is(const char *name)
{
	struct ts_device *ts = ts_core_hold_vaild_tp();
	bool ret = ts && !strcmp(ts->name, name);

	ts_core_release_vaild_tp();
	return ret;
}
EXPORT_SYMBOL(ts_core_vaild_tp_is);

bool ts_core_gesture_wakeup(void)
{
	struct ts_device *ts = ts_core_hold_vaild_tp();
	bool ret = ts && ts->get_gesture_enable && ts->get_gesture_enable();

	ts_core_release_vaild_tp();
	return ret;
}
EXPORT_SYMBOL(ts_core_gesture_wakeup);

/* with ts_core_users held for writing */
static void ts_core_set_vaild_tp_locked(struct ts_device *_ts_device, bool vaild)
{
	if (vaild) {
		g_ts.device_used = _ts_device;
		g_ts.ready = false;
		printk("[%s] now had vaild tp (%s)!", __func__, _ts_device->name);
	} else if (g_ts.device_used == _ts_device) {
		/* only the selected panel withdraws; stock cleared any (module exit of an unused driver) */
		g_ts.device_used = NULL;
		g_ts.ready = false;
		printk("[%s] tp exit (%s)!", __func__, _ts_device->name);
	}
	_ts_device->used = vaild;
}

void ts_core_set_vaild_tp(struct ts_device *_ts_device, bool vaild)
{
	down_write(&ts_core_users);
	ts_core_set_vaild_tp_locked(_ts_device, vaild);
	up_write(&ts_core_users);
}
EXPORT_SYMBOL(ts_core_set_vaild_tp);

/* the selected panel finished its probe: ts_core may call it from now on */
void ts_core_set_vaild_tp_ready(struct ts_device *_ts_device)
{
	down_write(&ts_core_users);
	if (g_ts.device_used == _ts_device)
		g_ts.ready = true;
	up_write(&ts_core_users);
}
EXPORT_SYMBOL(ts_core_set_vaild_tp_ready);

struct ts_device *ts_core_get_vaild_tp(void)
{
	return READ_ONCE(g_ts.device_used);
}
EXPORT_SYMBOL(ts_core_get_vaild_tp);

static bool ts_core_had_vaild_tp(void)
{
	return ts_core_get_vaild_tp() != NULL;
}

/* "msm_drm.dsi_display0=<panel>:..." -> "<panel>" */
static const char *ts_core_get_lcd_name_from_bootargs(void)
{
	static char lcd_name[64];
	struct device_node *chosen;
	const char *bootargs = NULL;
	const char *start;
	char *end;

	lcd_name[0] = '\0';

	chosen = of_find_node_by_path("/chosen");
	if (!chosen)
		return NULL;

	if (of_property_read_string(chosen, "bootargs", &bootargs))
		return NULL;

	start = strstr(bootargs, "msm_drm.dsi_display0=");
	if (!start)
		return NULL;

	start += strlen("msm_drm.dsi_display0=");
	if (!*start)
		return NULL;

	strlcpy(lcd_name, start, sizeof(lcd_name));
	end = strchr(lcd_name, ':');
	if (!end)
		end = strchr(lcd_name, ' ');
	if (end)
		*end = '\0';

	return lcd_name[0] ? lcd_name : NULL;
}

#define TS_MATCH	0
#define TS_NOT_MATCH	1
#define TS_FALLBACK	2

static int ts_core_select_tp_by_lcd_cmdline(struct i2c_client *client,
					    struct ts_device *ts_device)
{
	struct device *dev = &client->dev;
	struct device_node *np = dev->of_node;
	const char *lcd_name = ts_core_get_lcd_name_from_bootargs();
	const char *support_lcd = NULL;
	int ret, i, count;

	ts_device->dev = dev;
	strcpy(ts_device->name, dev->driver->name);
	strcpy(ts_device->tp_vcc_name, "vcc_i2c");
	ts_device->default_flag = false;

	if (!lcd_name)
		return TS_FALLBACK;

	printk("[%s] lcd_name from bootargs = %s\n", __func__, lcd_name);

	if (!np) {
		printk("[%s] %s no device node, fallback to ping\n", __func__,
		       ts_device->name);
		return TS_FALLBACK;
	}

	count = of_property_count_strings(np, "fiio,lcd-panel-names");
	if (count <= 0) {
		printk("[%s] %s no lcd-panel mapping, fallback to ping\n", __func__,
		       ts_device->name);
		return TS_FALLBACK;
	}

	for (i = 0; i < count; i++) {
		ret = of_property_read_string_index(np, "fiio,lcd-panel-names", i,
						    &support_lcd);
		if (ret < 0)
			continue;
		if (!strcmp(lcd_name, support_lcd)) {
			printk("[%s] lcd %s match tp %s\n", __func__, lcd_name,
			       ts_device->name);
			set_product_lcd_panel_name(lcd_name);
			printk("[%s] set product lcd panel name = %s\n", __func__,
			       lcd_name);
			return TS_MATCH;
		}
	}

	printk("[%s] lcd %s not match tp %s\n", __func__, lcd_name, ts_device->name);
	return TS_NOT_MATCH;
}

static int ts_core_parse_dt_basic(struct i2c_client *client,
				  struct ts_device *ts_device)
{
	struct device *dev = &client->dev;
	struct device_node *np = dev->of_node;
	u32 temp_val = 0;
	int ret;

	ts_device->dev = dev;

	ts_device->reset_gpio = of_get_named_gpio(np, "reset-gpio", 0);
	if (gpio_is_valid(ts_device->reset_gpio)) {
		ret = gpio_request(ts_device->reset_gpio, "reset-gpio");
		if (ret < 0)
			printk("[%s] reset gpio_request failed:%d\n", __func__, ret);
		printk("%s:ts_device->reset_gpio=%d, value = %d\n", __func__,
		       ts_device->reset_gpio, gpio_get_value(ts_device->reset_gpio));
	} else {
		printk("%s:Unable to get reset_gpio", __func__);
	}

	of_property_read_u32(np, "reg", &temp_val);
	ts_device->addr = temp_val;
	printk("%s:ts_device->addr=0x%x\n", __func__, ts_device->addr);

	ts_device->i2c_adapter = client->adapter->nr;
	printk("%s:ts_device->i2c_adapter = %d\n", __func__, ts_device->i2c_adapter);

	temp_val = 0;
	of_property_read_u32(np, "default-flags", &temp_val);
	ts_device->default_flag = temp_val ? true : false;
	printk("%s:ts_device->default_flag = %s\n", __func__,
	       ts_device->default_flag ? "ture" : "false");

	strcpy(ts_device->name, dev->driver->name);
	printk("%s:ts_device->name=%s\n", __func__, ts_device->name);
	strcpy(ts_device->tp_vcc_name, "vcc_i2c");
	printk("%s:ts_device->tp_vcc_name=%s\n", __func__, ts_device->tp_vcc_name);

	return 0;
}

static void power_ctrl(struct ts_device *_ts_device, bool enable)
{
	int ret;

	if (enable) {
		printk("[%s] regulator enable %s!\n", __func__, _ts_device->tp_vcc_name);
		msleep(1);
		if (!IS_ERR_OR_NULL(_ts_device->vcc_i2c)) {
			ret = regulator_enable(_ts_device->vcc_i2c);
			printk("[%s] %s = %dmV\n", __func__, _ts_device->tp_vcc_name,
			       regulator_get_voltage(_ts_device->vcc_i2c));
			if (ret)
				printk("enable vcc_i2c regulator failed,ret=%d\n", ret);
		}
	} else {
		printk("regulator disable !\n");
		msleep(1);
		if (!IS_ERR_OR_NULL(_ts_device->vcc_i2c)) {
			ret = regulator_disable(_ts_device->vcc_i2c);
			if (ret)
				printk("disable vcc_i2c regulator failed,ret=%d\n", ret);
		}
	}
}

static void device_deinit(struct ts_device *_ts_device)
{
	if (!IS_ERR_OR_NULL(_ts_device->vcc_i2c)) {
		printk("regulator_put vcc_i2c\n");
		regulator_put(_ts_device->vcc_i2c);
	}

	if (gpio_is_valid(_ts_device->reset_gpio))
		gpio_free(_ts_device->reset_gpio);
}

static int ts_core_try_to_ping(struct ts_device *ts_device)
{
	int ret;

	printk("[%s] try to ping ts device(%s@0x%x)\n", __func__, ts_device->name,
	       ts_device->addr);
	ret = ts_device->device_init(ts_device);
	if (ret) {
		printk("[%s] init failed...\n", __func__);
		return ret;
	}

	power_ctrl(ts_device, true);
	mdelay(50);
	ts_device->reset_ctrl(ts_device, 1);
	mdelay(50);
	ret = ts_device->ping_device(ts_device);
	ts_device->reset_ctrl(ts_device, 0);
	power_ctrl(ts_device, false);
	device_deinit(ts_device);

	if (!ret) {
		printk("[%s] ping ts device(%s@0x%x) success, choose it.\n", __func__,
		       ts_device->name, ts_device->addr);
	} else if (ts_device->default_flag) {
		printk("[%s] ping ts device(%s@0x%x) failed, but default choose it.\n",
		       __func__, ts_device->name, ts_device->addr);
		ret = 0;
	} else {
		printk("[%s] ping ts device(%s@0x%x) failed, maybe not exit...\n",
		       __func__, ts_device->name, ts_device->addr);
	}

	return ret;
}

int try_to_ping(struct i2c_client *client, struct ts_device *ts_device)
{
	int ret;

	printk("[%s] enter!", __func__);

	down_write(&ts_core_users);
	if (ts_core_had_vaild_tp()) {
		printk("[%s] allready had vaild tp", __func__);
		goto not_this;
	}

	ret = ts_core_select_tp_by_lcd_cmdline(client, ts_device);
	if (ret == TS_NOT_MATCH)
		goto not_this;

	if (ret == TS_FALLBACK) {
		ts_core_parse_dt_basic(client, ts_device);
		if (ts_core_try_to_ping(ts_device))
			goto not_this;
	}

	ts_core_set_vaild_tp_locked(ts_device, true);
	up_write(&ts_core_users);
	printk("[%s] exit!", __func__);
	return 0;

not_this:
	up_write(&ts_core_users);
	printk("[%s] not this touchscreen!", __func__);
	return -ENXIO;
}
EXPORT_SYMBOL(try_to_ping);
