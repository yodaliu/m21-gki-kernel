/* Host harness: the patched gpio_keys functions (cut verbatim into keys_ext.c by scripts/test-patch-sims.sh) with stubbed kernel APIs */
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#define KEY_VOLUMEDOWN 114
#define KEY_VOLUMEUP 115
#define KEY_NEXTSONG 163
#define KEY_PLAYPAUSE 164
#define KEY_PREVIOUSSONG 165
#define KEY_TV 377
#define EV_KEY 1
#define EV_ABS 3
#define IRQ_HANDLED 1
#define HRTIMER_MODE_REL 0
typedef int irqreturn_t; typedef int spinlock_t; typedef long ssize_t;
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define BUG_ON(c) do { if (c) abort(); } while (0)
#define spin_lock(l) (void)0
#define spin_unlock(l) (void)0
#define spin_lock_irqsave(l, f) ((void)(f))
#define spin_unlock_irqrestore(l, f) ((void)(f))
#define dev_err(...) (void)0
#define ms_to_ktime(x) (x)
#define msecs_to_jiffies(x) (x)
#define pr_info(...) (void)0
struct device; struct device_attribute;
static int kstrtouint(const char *s, int b, unsigned int *v) { (void)b; *v = (unsigned int)atoi(s); return 0; }
struct gpio_keys_button { unsigned int code; int type; int value; int wakeup; const char *desc; };
struct input_dev { void *drv; struct { void *parent; } dev; };
struct gpio_desc { int level; };
struct hrtimer { int x; }; struct delayed_work { int x; }; struct mutex { int x; };
static int *system_wq;
struct gpio_button_data {
	const struct gpio_keys_button *button; struct input_dev *input; struct gpio_desc *gpiod;
	unsigned short *code; struct delayed_work work; struct hrtimer debounce_timer;
	unsigned int software_debounce; unsigned int irq; spinlock_t lock;
	bool suspended; bool fiio_down; unsigned int fiio_down_code; bool debounce_use_hrtimer;
};
struct gpio_keys_hold_status { bool key_pre_is_hold, key_next_is_hold, key_pause_is_hold, key_volup_is_hold, key_voldown_is_hold, key_func_is_hold; };
struct gpio_keys_drvdata { bool change_keycode; bool change_keycode_req; unsigned int fiio_swap_down; spinlock_t fiio_lock;
	struct gpio_keys_hold_status hold; };
static struct gpio_keys_drvdata dd;
static void *dev_get_drvdata(struct device *d) { (void)d; return &dd; }
static void *input_get_drvdata(struct input_dev *i) { return i->drv; }
static int gpiod_get_value(struct gpio_desc *d) { return d->level; }
static int gpiod_get_value_cansleep(struct gpio_desc *d) { return d->level; }
static void pm_stay_awake(void *p) { (void)p; }
static void hrtimer_start(struct hrtimer *t, int a, int b) { (void)t; (void)a; (void)b; }
static void mod_delayed_work(int *q, struct delayed_work *w, int d) { (void)q; (void)w; (void)d; }
static char log_[512]; static int down[400];
static void input_event(struct input_dev *i, unsigned int t, unsigned int c, int v)
{ (void)i; (void)t; char b[24]; snprintf(b, sizeof b, "%u=%d ", c, v); strcat(log_, b); down[c] = v; }
#define input_report_key(i, c, v) input_event(i, EV_KEY, c, v)
#include "keys_ext.c"

static struct input_dev in = { &dd };
static void swap(int on) { change_key_code_store(NULL, NULL, on ? "1" : "0", 2); }  /* sysfs change_key_code */
static struct gpio_keys_button bup = { KEY_VOLUMEUP, EV_KEY, 1, 1, "volume_up" }, bdn = { KEY_VOLUMEDOWN, EV_KEY, 1, 1, "volume_down" };
static unsigned short cup = KEY_VOLUMEUP, cdn = KEY_VOLUMEDOWN;
static struct gpio_desc gup, gdn;
static struct gpio_button_data up = { &bup, &in, &gup, &cup }, dn = { &bdn, &in, &gdn, &cdn };
static void reset(void) { memset(&dd, 0, sizeof dd); up.fiio_down = dn.fiio_down = 0; up.suspended = dn.suspended = 0;
	gup.level = gdn.level = 0; log_[0] = 0; memset(down, 0, sizeof down); }
static void irq(struct gpio_button_data *b, int lvl) { b->gpiod->level = lvl; gpio_keys_gpio_isr(0, b); }
static void deb(struct gpio_button_data *b) { gpio_keys_gpio_report_event(b); }   /* debounced report */
static void phys(struct gpio_button_data *b, int lvl) { irq(b, lvl); deb(b); }
static int fails;
static void check(const char *name, const char *want)
{ int stuck = 0; for (int i = 0; i < 400; i++) stuck |= down[i];
  int ok = !strcmp(log_, want) && !stuck; fails += !ok;
  printf("%s %-58s got [%s]%s\n", ok ? "PASS" : "FAIL", name, log_, stuck ? " STUCK" : ""); }
int main(void)
{
	reset(); phys(&up, 1); dd.hold.key_volup_is_hold = dd.hold.key_voldown_is_hold = 1; phys(&up, 0);
	check("press, HOLD on, release", "115=1 115=0 ");
	reset(); dd.hold.key_volup_is_hold = 1; phys(&up, 1); phys(&up, 0);
	check("HOLD on, press, release (blocked)", "");
	reset(); phys(&up, 1); dd.hold.key_volup_is_hold = dd.hold.key_voldown_is_hold = 1; phys(&dn, 1); phys(&dn, 0); phys(&up, 0);
	check("A down, HOLD on, B press/release, A release", "115=1 115=0 ");
	reset(); phys(&up, 1); swap(1); phys(&up, 0);
	check("swap turned on while pressed", "115=1 115=0 ");
	reset(); phys(&up, 1); phys(&dn, 1); phys(&up, 0); phys(&dn, 0);
	check("two keys, no HOLD", "115=1 114=1 115=0 114=0 ");
	/* review case: swap on, HOLD on physical volume-down only, wake with physical volume-up */
	reset(); swap(1); dd.hold.key_voldown_is_hold = 1; up.suspended = dn.suspended = 1;
	irq(&up, 1); up.suspended = dn.suspended = 0; deb(&up); deb(&dn); phys(&up, 0);
	check("wake by vol-up with swap, resume reports both, release", "114=1 114=1 114=0 ");
	reset(); up.suspended = 1; irq(&up, 1); up.gpiod->level = 0; up.suspended = 0; deb(&up);
	check("wake press, key already up at debounce", "115=1 115=0 ");
	reset(); dd.hold.key_volup_is_hold = 1; up.suspended = 1; irq(&up, 1); up.suspended = 0; deb(&up); phys(&up, 0);
	check("wake by a held key (blocked)", "");
	reset(); swap(1); up.suspended = 1; irq(&up, 1); swap(0); up.suspended = 0; deb(&up); phys(&up, 0);
	check("wake with swap, swap off before release", "114=1 114=1 114=0 ");
	/* review round 3: swap off before the resume scan, which reports every button; vol-up still held */
	reset(); swap(1); up.suspended = dn.suspended = 1; irq(&up, 1);
	swap(0); up.suspended = dn.suspended = 0; deb(&up); deb(&dn);
	{ int held_ok = down[KEY_VOLUMEDOWN] == 1; phys(&up, 0);
	  if (!held_ok) strcat(log_, "(released while still held) ");
	  check("wake with swap, swap off, resume scans both, release", "114=1 114=1 114=0 "); }
	reset(); phys(&up, 1); deb(&dn); phys(&up, 0);
	check("scan of an idle key sends nothing", "115=1 115=0 ");
	/* review round 4: vol-up held, swap on, vol-down pressed: it must not share code 115 with vol-up */
	reset(); phys(&up, 1); swap(1); phys(&dn, 1); phys(&dn, 0);
	{ int mid_ok = down[KEY_VOLUMEUP] == 1; phys(&up, 0);
	  if (!mid_ok) strcat(log_, "(115 up while vol-up held) ");
	  check("vol-up held, swap on, vol-down press/release, vol-up release", "115=1 114=1 114=0 115=0 "); }
	reset(); phys(&up, 1); swap(1); phys(&dn, 1); phys(&up, 0);
	{ int mid_ok = down[KEY_VOLUMEDOWN] == 1; phys(&dn, 0);
	  if (!mid_ok) strcat(log_, "(114 up while vol-down held) ");
	  check("same, released in the other order", "115=1 114=1 115=0 114=0 "); }
	reset(); phys(&up, 1); swap(1); phys(&up, 0); phys(&up, 1); phys(&up, 0);
	check("swap pending while held applies after the release", "115=1 115=0 114=1 114=0 ");
	return fails != 0;
}
