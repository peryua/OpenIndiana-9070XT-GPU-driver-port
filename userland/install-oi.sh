#!/bin/sh
# install-oi.sh MODULE FIRMWAREDIR
# run as root on openindiana after oi-mesa-build.sh and oi-xorg-build.sh
# MODULE is the amdgpu file tools/Makefile built
# FIRMWAREDIR is the amdgpu dir from linux-firmware
# makes a new boot environment called amdgpu with the driver firmware mesa 26
# and x with glamor and makes it the default the boot environment you run now
# doesnt change it stays in the loader menu under select boot environment as the way back
set -e
[ $# -eq 2 ] || { echo "usage: $0 MODULE FIRMWAREDIR"; exit 1; }
D=$(cd "$(dirname "$0")" && pwd)
MOD=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
FW=$(cd "$2" && pwd)
BE=amdgpu
R=/mnt/$BE
for f in /var/tmp/mesa26-oi.tgz /var/tmp/xorg-glamor-oi.tgz; do
	[ -f $f ] || { echo "$f missing run the build scripts first"; exit 1; }
done

# running it again starts over from the boot environment you run now
beadm umount $BE 2>/dev/null || true
if beadm list $BE > /dev/null 2>&1; then
	[ "$(beadm list -H | awk -F';' '$3 ~ /N/ {print $1}')" != $BE ] || \
	    { echo "youre running from $BE boot the old one to run this again"; exit 1; }
	beadm destroy -Ffs $BE
fi
beadm create $BE
mkdir -p $R && beadm mount $BE $R
trap 'beadm umount $R 2>/dev/null' EXIT

# /opt has to be inside the boot environment or the old one would see mesa 26 too
[ "$(df -h /opt | awk 'NR==2 {print $1}')" = "$(df -h / | awk 'NR==2 {print $1}')" ] || \
    { echo "/opt is a separate dataset not installing"; exit 1; }

# driver and firmware
cp "$MOD" $R/kernel/drv/amd64/amdgpu
chmod 755 $R/kernel/drv/amd64/amdgpu
mkdir -p $R/lib/firmware/amdgpu
cp "$FW"/*.bin $R/lib/firmware/amdgpu/
grep -q '^amdgpu ' $R/etc/name_to_major || \
    add_drv -b $R -n -i '"pciex1002,7550"' -m '* 0666 root sys' amdgpu
# /dev/dri/card0 and /dev/dri/renderD128
grep -q 'ddi_display:drm' $R/etc/devlink.tab || \
    printf 'type=ddi_display:drm;minor=drm0\tdri/card\\N0\ntype=ddi_display:drm;minor=renderD128\tdri/renderD128\n' \
    >> $R/etc/devlink.tab

# userland mesa 26 and x with glamor in /opt
gtar xzf /var/tmp/mesa26-oi.tgz -C $R
gtar xzf /var/tmp/xorg-glamor-oi.tgz -C $R
chown root:bin $R/opt/xorg-glamor/bin/Xorg
chmod 4555 $R/opt/xorg-glamor/bin/Xorg		# setuid like the oi /usr/bin/Xorg
cp "$D/xorg-amdgpu.conf" $R/etc/X11/xorg-amdgpu.conf
pkg -R $R install -q x11/demo/mesa-demos runtime/clang-21 x11/library/libepoxy \
    x11/library/libxi || [ $? -eq 4 ]
# programs only use mesa 26 where the gpu driver is there
grep -q mesa26 $R/etc/profile || \
    echo '[ -c /dev/dri/card0 ] && LD_LIBRARY_PATH_64=/opt/mesa26/lib && export LD_LIBRARY_PATH_64' >> $R/etc/profile

# startx picks the gpu x when /dev/dri/card0 exists home is shared by both boot environments
for h in /export/home/*; do
	if [ -f $h/.xserverrc ]; then
		[ -f $h/.xserverrc.fb-only ] || cp -p $h/.xserverrc $h/.xserverrc.fb-only
		cat "$D/xserverrc" > $h/.xserverrc		# keeps owner and mode
	else
		cp "$D/xserverrc" $h/.xserverrc
		chmod 755 $h/.xserverrc
		chown "$(ls -ld $h | awk '{print $3}')" $h/.xserverrc
	fi
done

bootadm update-archive -R $R
beadm umount $R
trap - EXIT
beadm activate $BE
beadm list
echo "done reboot then log in and run startx"
