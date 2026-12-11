#!/system/bin/sh
# Switching to USB DAC mode sets sys.usb.config=uac2. The vendor action for it
# (/vendor/etc/init/hw/init.fiio.usb.rc) stops adbd and removes the links
# configs/b.1/f1..f9, but the Android USB gadget HAL names its links function0,
# function1 (ffs.mtp, ffs.adb), so those stay. Binding then fails on ffs.adb
# ("udc ...: failed to start g1: -19"), the host sees no device, and USB stays
# down until adbd restarts.
# Fix: once uac2 is set and the gadget is unbound, drop the functionN links and
# write UDC again, so only uac2.0 (f1) is bound.
G=/config/usb_gadget/g1
C=$G/configs/b.1
handled=0
while true; do
  if [ "$(getprop sys.usb.config)" = uac2 ]; then
    if [ $handled = 0 ]; then
      sleep 1
      if [ -z "$(cat $G/UDC 2>/dev/null)" ] && [ -L $C/f1 ]; then
        for l in $C/function*; do [ -L "$l" ] && rm "$l"; done
        echo "$(getprop sys.usb.controller)" > $G/UDC
        log -t m21_uac_fix "rebound uac2: UDC=$(cat $G/UDC)"
      fi
      handled=1
    fi
  else
    handled=0
  fi
  sleep 2
done
