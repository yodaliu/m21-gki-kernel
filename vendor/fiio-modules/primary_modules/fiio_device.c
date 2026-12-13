// SPDX-License-Identifier: GPL-2.0
/* Registry of FiiO drivers, looked up by name. */
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/rwsem.h>

#include <fiio/fiio_device.h>

LIST_HEAD(device_list);
EXPORT_SYMBOL(device_list);

static DEFINE_MUTEX(lock);
/*
 * FiiO M21 rebuild: fiio_device_load_all() runs each load_work hook with
 * load_users held for reading, after checking that its driver is still
 * registered; fiio_device_unregister() takes load_users for writing once the
 * driver is off the list, so it returns only after a hook already running in
 * that driver has returned (a hook may schedule work the driver's remove
 * then cancels). Hooks look drivers up under `lock`, a different lock, and
 * must not unregister. Stock fiio_load walked device_list with no lock.
 */
static DECLARE_RWSEM(load_users);

int fiio_device_register(struct fiio_device_driver *drv)
{
	struct fiio_device *fdev;

	fdev = kzalloc(sizeof(*fdev), GFP_KERNEL);
	if (!fdev)
		return -ENOMEM;

	fdev->driver = drv;
	mutex_lock(&lock);
	list_add(&fdev->list, &device_list);
	mutex_unlock(&lock);

	return 0;
}
EXPORT_SYMBOL(fiio_device_register);

void fiio_device_unregister(struct fiio_device_driver *drv)
{
	struct fiio_device *fdev;

	bool found = false;

	mutex_lock(&lock);
	list_for_each_entry(fdev, &device_list, list) {
		if (fdev->driver == drv) {
			list_del(&fdev->list);
			kfree(fdev);
			found = true;
			break;
		}
	}
	mutex_unlock(&lock);

	/* wait for a load_work hook of drv that fiio_device_load_all() is running */
	if (found) {
		down_write(&load_users);
		up_write(&load_users);
	}
}
EXPORT_SYMBOL(fiio_device_unregister);

static bool fiio_device_registered(struct fiio_device_driver *drv)
{
	struct fiio_device *fdev;
	bool ret = false;

	mutex_lock(&lock);
	list_for_each_entry(fdev, &device_list, list) {
		if (fdev->driver == drv) {
			ret = true;
			break;
		}
	}
	mutex_unlock(&lock);
	return ret;
}

/*
 * Run the load_work hook of every registered driver, in list order (the
 * last registered first, as stock fiio_load). The drivers are taken from a
 * snapshot of the list; one unregistered meanwhile is skipped.
 */
int fiio_device_load_all(void)
{
	struct fiio_device_driver **drv;
	struct fiio_device *fdev;
	int n = 0, i;

	mutex_lock(&lock);
	list_for_each_entry(fdev, &device_list, list)
		n++;
	drv = kmalloc_array(n ?: 1, sizeof(*drv), GFP_KERNEL);
	if (!drv) {
		mutex_unlock(&lock);
		return -ENOMEM;
	}
	i = 0;
	list_for_each_entry(fdev, &device_list, list)
		drv[i++] = fdev->driver;
	mutex_unlock(&lock);

	for (i = 0; i < n; i++) {
		down_read(&load_users);
		if (drv[i]->load_work && fiio_device_registered(drv[i]))
			drv[i]->load_work();
		up_read(&load_users);
	}
	kfree(drv);
	return 0;
}
EXPORT_SYMBOL(fiio_device_load_all);

struct fiio_device_driver *fiio_device_get_by_name(const char *name)
{
	struct fiio_device_driver *drv = NULL;
	struct fiio_device *fdev;

	mutex_lock(&lock);
	list_for_each_entry(fdev, &device_list, list) {
		if (!strcmp(fdev->driver->name, name)) {
			drv = fdev->driver;
			break;
		}
	}
	mutex_unlock(&lock);

	return drv;
}
EXPORT_SYMBOL(fiio_device_get_by_name);

void *fiio_device_get_data_by_name(const char *name)
{
	struct fiio_device_driver *driver;

	driver = fiio_device_get_by_name(name);
	if (!driver)
		return NULL;

	return driver->private_data;
}
EXPORT_SYMBOL(fiio_device_get_data_by_name);
