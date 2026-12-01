// SPDX-License-Identifier: GPL-2.0
/*
 * The fiio_attr platform device holds the files of every attribute set
 * registered with fiio_device_attribute_register() (fiio_primary_modules).
 */
#define pr_fmt(fmt) "[fiio_attr]: " fmt

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <fiio/fiio_attr.h>

#include "fiio_underlay.h"

static int fiio_attr_remove(struct platform_device *pdev)
{
	fiio_device_attribute_detach(&pdev->dev);
	return 0;
}

static int fiio_attr_probe(struct platform_device *pdev)
{
	pr_err("%s start...", __func__);
	fiio_device_attribute_attach(&pdev->dev);
	pr_err("%s end ", __func__);
	return 0;
}

static const struct of_device_id fiio_attr_dt_match[] = {
	{ .compatible = "fiio,fiio_attr" },
	{},
};
MODULE_DEVICE_TABLE(of, fiio_attr_dt_match);

static struct platform_driver fiio_attr_driver = {
	.probe = fiio_attr_probe,
	.remove = fiio_attr_remove,
	.driver = {
		.name = "fiio_attr",
		.owner = THIS_MODULE,
		.of_match_table = fiio_attr_dt_match,
	},
};

int fiio_attr_init(void)
{
	int ret;

	ret = platform_driver_register(&fiio_attr_driver);
	if (ret)
		printk(KERN_ERR "unable to register platform device\n");

	return ret;
}
EXPORT_SYMBOL(fiio_attr_init);

void fiio_attr_exit(void)
{
	platform_driver_unregister(&fiio_attr_driver);
}
EXPORT_SYMBOL(fiio_attr_exit);

MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);
MODULE_IMPORT_NS(CRYPTO_INTERNAL);
