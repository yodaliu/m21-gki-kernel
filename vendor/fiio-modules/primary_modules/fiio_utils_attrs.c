// SPDX-License-Identifier: GPL-2.0
/*
 * Registry of sysfs attribute arrays. The files live on the fiio_attr device
 * (fiio_underlay_modules): sets registered before it attaches are created when
 * it attaches, later sets at once, and unregistering a set removes its files.
 */
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/cdev.h>

#include <fiio/fiio_attr.h>

LIST_HEAD(g_fiio_attrs_list);
EXPORT_SYMBOL(g_fiio_attrs_list);

static DEFINE_MUTEX(lock);
/* the fiio_attr device while it is bound */
static struct device *attr_dev;

/* a set that fails is rolled back and reported, the others are kept */
static void fiio_attr_create_files(struct fiio_device_attribute *fattr)
{
	int error = 0;
	int i;

	for (i = 0; i < fattr->num_attr; i++) {
		error = device_create_file(attr_dev, &fattr->attrs[i]);
		if (error)
			break;
	}

	if (error) {
		pr_err("[%s] create file (%s) failed: %d\n", __func__,
		       fattr->attrs->attr.name, error);
		while (--i >= 0)
			device_remove_file(attr_dev, &fattr->attrs[i]);
		return;
	}

	fattr->created = true;
	printk("[%s] create file (%s) successed!\n", __func__, fattr->attrs->attr.name);
}

static void fiio_attr_remove_files(struct fiio_device_attribute *fattr)
{
	int i;

	if (!fattr->created)
		return;

	for (i = 0; i < fattr->num_attr; i++)
		device_remove_file(attr_dev, &fattr->attrs[i]);
	fattr->created = false;
}

int fiio_device_attribute_register(const struct device_attribute *attrs,
				   unsigned int num_attr)
{
	struct fiio_device_attribute *fattr;

	fattr = kzalloc(sizeof(*fattr), GFP_KERNEL);
	if (!fattr)
		return -ENOMEM;

	printk("[%s] fiio register attr %s!\n", __func__, attrs->attr.name);
	fattr->attrs = attrs;
	fattr->num_attr = num_attr;
	mutex_lock(&lock);
	list_add(&fattr->list, &g_fiio_attrs_list);
	if (attr_dev)
		fiio_attr_create_files(fattr);
	mutex_unlock(&lock);

	return 0;
}
EXPORT_SYMBOL(fiio_device_attribute_register);

void fiio_device_attribute_unregister(const struct device_attribute *attrs)
{
	struct fiio_device_attribute *fattr;

	mutex_lock(&lock);
	list_for_each_entry(fattr, &g_fiio_attrs_list, list) {
		if (fattr->attrs == attrs) {
			if (attr_dev)
				fiio_attr_remove_files(fattr);
			list_del(&fattr->list);
			kfree(fattr);
			break;
		}
	}
	mutex_unlock(&lock);
}
EXPORT_SYMBOL(fiio_device_attribute_unregister);

/* called by fiio_attr at probe: create the files of every registered set */
void fiio_device_attribute_attach(struct device *dev)
{
	struct fiio_device_attribute *fattr;

	mutex_lock(&lock);
	attr_dev = dev;
	list_for_each_entry(fattr, &g_fiio_attrs_list, list)
		fiio_attr_create_files(fattr);
	mutex_unlock(&lock);
}
EXPORT_SYMBOL(fiio_device_attribute_attach);

/* called by fiio_attr at remove: remove every file it created */
void fiio_device_attribute_detach(struct device *dev)
{
	struct fiio_device_attribute *fattr;

	mutex_lock(&lock);
	if (attr_dev == dev) {
		list_for_each_entry(fattr, &g_fiio_attrs_list, list)
			fiio_attr_remove_files(fattr);
		attr_dev = NULL;
	}
	mutex_unlock(&lock);
}
EXPORT_SYMBOL(fiio_device_attribute_detach);
