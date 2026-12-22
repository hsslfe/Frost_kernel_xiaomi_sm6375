set -e
cd positron
ui_print() { :; }
getprop() { if [ "$1" = ro.product.device ]; then echo "$mock"; fi; }
abort() { exit 1; }
file_getprop() { grep "^$2=" "$1" | tail -n1 | cut -d= -f2-; }
do_devicecheck() {
  [ "$(file_getprop anykernel.sh do.devicecheck)" == 1 ] || return 1;
  local device devicename match product testname vendordevice vendorproduct;
  ui_print "Checking device...";
  device=$(getprop ro.product.device 2>/dev/null);
  product=$(getprop ro.build.product 2>/dev/null);
  vendordevice=$(getprop ro.product.vendor.device 2>/dev/null);
  vendorproduct=$(getprop ro.vendor.product.device 2>/dev/null);
  for testname in $(grep '^device.name.*=' anykernel.sh | cut -d= -f2-); do
    for devicename in $device $product $vendordevice $vendorproduct; do
      if [ "$devicename" == "$testname" ]; then
        ui_print "$testname" " ";
        match=1;
        break 2;
      fi;
    done;
  done;
  if [ ! "$match" ]; then
    abort " " "Unsupported device. Aborting...";
  fi;
}

for mock in veux peux ruby "" sweet "veux2"; do
  if (do_devicecheck); then result=allowed; else result=denied; fi
  case "$mock" in
    veux|peux) [ "$result" = allowed ];;
    *) [ "$result" = denied ];;
  esac
  echo "PASS device '${mock}' $result"
done
