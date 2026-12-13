/* Host harness: the patched UAC2 event queue and uevent work (cut verbatim into uac_ext.c by scripts/test-patch-sims.sh) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#include <stddef.h>
typedef int spinlock_t; struct work_struct { int x; };
#define spin_lock_irqsave(l, f) ((void)(f))
#define spin_unlock_irqrestore(l, f) ((void)(f))
#define pr_debug(...) (void)0
#define GFP_KERNEL 0
#define KOBJ_CHANGE 0
static int queued, system_wq;
static void queue_work(int q, struct work_struct *w) { (void)q; (void)w; queued++; }
static char *kasprintf(int g, const char *fmt, ...) { char *s; va_list a; (void)g; va_start(a, fmt); if (vasprintf(&s, fmt, a) < 0) s = NULL; va_end(a); return s; }
#define kfree free
struct kobject { int x; }; struct device { struct kobject kobj; };
static struct device dev0; static struct { struct device *this_device; } uac2_device = { &dev0 };
static char log_[1024];
static void kobject_uevent_env(struct kobject *k, int a, char **envp)
{ (void)k; (void)a; strcat(log_, "["); for (int i = 0; envp[i]; i++) { if (i) strcat(log_, " "); strcat(log_, envp[i]); } strcat(log_, "] "); }
struct f_uac2_opts {
	int c_srate;
	struct work_struct work;
	spinlock_t evq_lock;
	struct uac2_event { bool start; int srate; int format; int setup; } evq[8];
	unsigned int evq_head, evq_len;
	int evq_setup;
	int format; bool uac2_status; bool setup_changed; bool setup;
};
#include "uac_ext.c"
static struct f_uac2_opts o;
static void reset(void) { memset(&o, 0, sizeof o); o.evq_setup = -1; log_[0] = 0; queued = 0; }
/* the service must see START and STOP alternate, starting with START */
static int alternates(const char *l)
{ int want_start = 1; for (const char *p = l; (p = strstr(p, "UAC_STATE=")); p += 10) {
	int s = !strncmp(p + 10, "START", 5); if (s != want_start) return 0; want_start = !want_start; } return 1; }
static void first_packet(int rate, int fmt) { o.c_srate = rate; o.format = fmt; uac2_queue_event(&o, true); }  /* u_audio.c */
static void set_alt(int alt) { if (alt) o.format = alt != 1; if (!o.setup) { o.setup_changed = true; o.setup = true; } uac2_report_stop(&o); }
static void work(void) { uac2_sendevent_work(&o.work); }
static int fails;
static void check(const char *n, const char *want) { int ok = !strcmp(log_, want); fails += !ok; printf("%s %s\n     got  %s\n", ok ? "PASS" : "FAIL", n, log_); if (!ok) printf("     want %s\n", want); }
int main(void)
{
	reset(); set_alt(1); first_packet(96000, 0); work(); set_alt(0); work();
	check("PCM stream then alt 0", "[UAC_STATE=START UAC_SRATE=96000 UAC_FORMAT=PCM UAC_SETUP=TRUE] [UAC_STATE=STOP UAC_SRATE=0 UAC_FORMAT=UNKNOW] ");
	/* review case: START PCM delivered, alt 0 queued, DSD first packet before the work runs */
	reset(); set_alt(1); first_packet(96000, 0); work(); set_alt(0); set_alt(2); first_packet(192000, 1); work(); set_alt(0); work();
	check("PCM, quick switch to DSD before the work runs, alt 0",
	      "[UAC_STATE=START UAC_SRATE=96000 UAC_FORMAT=PCM UAC_SETUP=TRUE] [UAC_STATE=STOP UAC_SRATE=0 UAC_FORMAT=UNKNOW] "
	      "[UAC_STATE=START UAC_SRATE=192000 UAC_FORMAT=DSD] [UAC_STATE=STOP UAC_SRATE=0 UAC_FORMAT=UNKNOW] ");
	reset(); set_alt(1); first_packet(44100, 0); set_alt(0); work();
	check("START and STOP both pending", "[UAC_STATE=START UAC_SRATE=44100 UAC_FORMAT=PCM UAC_SETUP=TRUE] [UAC_STATE=STOP UAC_SRATE=0 UAC_FORMAT=UNKNOW] ");
	reset(); set_alt(0); set_alt(0); work();
	check("alt 0 without a stream sends nothing", "");
	reset(); set_alt(1);
	for (int i = 0; i < 6; i++) { first_packet(48000 + i, 0); set_alt(0); }
	work();
	{ int n = 0; for (char *p = log_; (p = strstr(p, "UAC_STATE")); p++) n++;
	  int ok = n == 8 && strstr(log_, "UAC_SRATE=48005") && strstr(log_ + strlen(log_) - 50, "STOP"); fails += !ok;
	  printf("%s queue full: 6 streams queued, the newest 4 kept in order (%d events sent, last is STOP)\n", ok ? "PASS" : "FAIL", n); }
	/* review round 3: START delivered, the work stalls, then STOP and four DSD START/STOP pairs (9 events) */
	reset(); set_alt(1); first_packet(44100, 0); work();
	set_alt(0); for (int i = 0; i < 4; i++) { set_alt(2); first_packet(176400 + i, 1); set_alt(0); }
	work();
	{ int ok = alternates(log_) && !strncmp(log_ + strlen("[UAC_STATE=START UAC_SRATE=44100 UAC_FORMAT=PCM UAC_SETUP=TRUE] "), "[UAC_STATE=STOP", 15)
	           && strstr(log_, "UAC_SRATE=176403"); fails += !ok;
	  printf("%s full queue keeps the STOP of a sent START, START/STOP alternate, newest stream kept\n     got  %s\n", ok ? "PASS" : "FAIL", log_); }
	/* a UAC_SETUP change on a dropped event is not lost */
	reset(); set_alt(1);
	for (int i = 0; i < 6; i++) { first_packet(48000 + i, 0); set_alt(0); }
	work();
	{ int ok = alternates(log_) && strstr(log_, "UAC_SETUP=TRUE"); fails += !ok;
	  printf("%s UAC_SETUP of a dropped event moves to the next one\n", ok ? "PASS" : "FAIL"); }
	return fails != 0;
}
