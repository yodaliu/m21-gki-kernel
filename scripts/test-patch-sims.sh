#!/bin/bash
# Host regression tests for the FiiO logic in patches 0003 (gpio-keys HOLD/wakeup) and 0005 (f_uac2 uevents):
# the functions are cut out of the patched source tree verbatim and run against stubbed kernel APIs.
# Usage: scripts/test-patch-sims.sh        Environment: SRC (patched ACK tree, default $HOME/kernel-common)
set -euo pipefail
D=$(cd "$(dirname "$0")/sim" && pwd); SRC=${SRC:-$HOME/kernel-common}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
line() { grep -n "$1" "$2" | head -1 | cut -d: -f1; }

F=$SRC/drivers/input/keyboard/gpio_keys.c
{ sed -n "$(line '^static ssize_t change_key_code_store' $F),\$p" $F | sed '/^}/q'
  sed -n "$(line '^static bool gpio_keys_is_held' $F),$(( $(line '^static void gpio_keys_debounce_event' $F) - 1 ))p" $F
  sed -n "$(line '^static irqreturn_t gpio_keys_gpio_isr' $F),$(( $(line '^static enum hrtimer_restart gpio_keys_irq_timer' $F) - 1 ))p" $F
} > "$T/keys_ext.c"
echo "== 0003 gpio-keys"; gcc -Wall -Wno-unused-function -I"$T" -o "$T/keys" "$D/keys_harness.c"; "$T/keys"

G=$SRC/drivers/usb/gadget/function
{ sed -n "$(line '^#define UAC2_EVQ' $G/u_uac2.h),$(( $(grep -n '^#endif' $G/u_uac2.h | tail -1 | cut -d: -f1) - 1 ))p" $G/u_uac2.h
  s=$(line '^static void send_uac2_sample_change_uevent' $G/f_uac2.c); e=$(line '^static void uac2_report_stop' $G/f_uac2.c)
  sed -n "$s,$((e - 1))p" $G/f_uac2.c; sed -n "$e,\$p" $G/f_uac2.c | sed '/^}/q'
} > "$T/uac_ext.c"
echo "== 0005 f_uac2"; gcc -Wall -I"$T" -o "$T/uac" "$D/uac_harness.c"; "$T/uac"
echo "all passed"
