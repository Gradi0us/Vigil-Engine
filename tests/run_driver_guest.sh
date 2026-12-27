#!/bin/sh
# Run with a host build of vigil-run. The prefix and PE fixtures are disposable.
set -eu
runner=$(realpath "${1:?path to vigil-run}")
src=$(realpath "$(dirname "$0")/../engine/guest/driver_lab.c")
work=$(mktemp -d)
cd "$work"
export VIGIL_ROOT="$work/prefix"
mkdir prefix
cc=${WCC:-x86_64-w64-mingw32-gcc}
"$cc" -Wall -Werror "$src" -ladvapi32 -o driver_lab.exe
VIGIL_DRIVER_LAB=0 timeout 20 "$runner" driver_lab.exe
VIGIL_DRIVER_LAB=1 timeout 20 "$runner" driver_lab.exe lab
if [ -n "${WDF_LAB:-}" ]; then
    lab=$WDF_LAB
    "$cc" -DBUILD_LOADER -shared "$lab/binding.c" "$lab/echo_provider.c" -o VigilBind.dll -Wl,--out-implib,libbind.a
    "$cc" "$lab/client.c" -L. -lbind -o VigilClient.exe
    "$cc" -DVIGIL_SYNC15 -DVIGIL_MS115 -I"${KMDF115:?KMDF header directory}" -I/usr/x86_64-w64-mingw32/include/ddk -nostdlib -shared -Wl,--entry,DriverEntry,--subsystem,native "$lab/echo.c" -L. -lbind -lntoskrnl -o VigilEcho.sys
    timeout 20 "$runner" VigilClient.exe > results
    cat results
    for marker in NONPNP BIND_MEMORY DEVICE_IO QUEUE_RESUME REQUEST_CANCEL; do
        grep -q "^VIGIL_${marker}_OK" results
    done
fi
