#!/system/bin/sh
# FiiO's /vendor/bin/init.kernel.post_boot-bengal.sh ends with "echo Y > .../qcom_lpm/parameters/sleep_disabled"
# (configure_performance_parameters, "disable low power mode"), so the CPUs only ever use WFI.
# Wait until that script has run (it sets vendor.post_boot.parsed=1), then allow the deeper states again.
P=/sys/devices/system/cpu/qcom_lpm/parameters/sleep_disabled
i=0
until [ "$(getprop vendor.post_boot.parsed)" = 1 ] || [ $i -ge 180 ]; do sleep 1; i=$((i+1)); done
sleep 5
[ -w "$P" ] && echo N > "$P"
