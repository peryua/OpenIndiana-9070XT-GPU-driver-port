#!/bin/sh
# oi-xorg-build.sh OIDIR
# rebuilds the openindiana xorg-server 1.19.7 with their patches and options but with
# glamor against mesa 26 from /opt/mesa26 and installs it to /opt/xorg-glamor
# the normal oi x stays like it is
# OIDIR is components/x11/xorg-server from a git clone of oi-userland
# tested with oi-userland commit de474ab4a7a75ca6722647bd6ad33d5d51e1b17c
# run as root after oi-mesa-build.sh
set -ex
[ -f "$1/mapfile-Xorg-externs.i386" ] || { echo "usage: $0 /path/to/oi-userland/components/x11/xorg-server"; exit 1; }
O=$(cd "$1" && pwd)
P=/opt/xorg-glamor
M=/opt/mesa26
D=/var/tmp/xb
pkg install -q x11/header/x11-protocols x11/library/xtrans developer/build/autoconf/xorg-macros \
    x11/library/libxkbfile x11/library/libxres x11/library/xcb-util-cursor x11/library/xcb-util-errors \
    system/header/header-drm x11/library/libxfont2 x11/library/libxv x11/font-util \
    x11/library/libdmx diagnostic/scanpci library/graphics/pixman x11/library/libepoxy \
    developer/build/autoconf developer/build/automake developer/build/libtool \
    developer/macro/gnu-m4 x11/library/libxshmfence system/header/header-audio || [ $? -eq 4 ]
mkdir -p $D && cd $D
[ -f xorg-server-1.19.7.tar.bz2 ] || curl -fLO https://www.x.org/releases/individual/xserver/xorg-server-1.19.7.tar.bz2
[ "$(digest -a sha256 xorg-server-1.19.7.tar.bz2)" = 7112f7128a4f5b06ceb8bba1bdc5e5c9e0fae682a42d35218bc12ba693f4c80c ]
rm -rf xorg-server-1.19.7 && bzip2 -dc xorg-server-1.19.7.tar.bz2 | gtar xf -
cd xorg-server-1.19.7
cp -r $O/srcs/* .
for p in $(ls $O/patches/*.patch | sort); do gpatch -p1 -s < $p; done
# mesa 26 dri_interface.h pulls in stdbool.h and that turns the union member bool into _Bool
gsed -i 's/^typedef union {$/#pragma push_macro("bool")\n#undef bool\n&/; s/^} ValueUnion;$/&\n#pragma pop_macro("bool")/' hw/xfree86/common/xf86Opt.h
# the oi patches turn off the __driDriverGetExtensions_<name> lookup with #if 0 but the mesa 26 dri stub
# libdril only exports those getters so without this aiglx finds no swrast and glx has no visuals
perl -0pi -e 's/#if 0\n(    if \(asprintf\(&get_extensions_name.*?    if \(!extensions\)\n)#endif\n/$1/s' glx/glxdricommon.c
awk '/^#if 0/{z=1} /^#endif/{z=0} z && /get_extensions_name/{f=1} END{exit !f}' glx/glxdricommon.c && \
    { echo "glxdricommon.c: getter fix did not apply"; exit 1; }
PATH=/usr/gnu/bin:$PATH autoreconf --install --force > /dev/null
export PKG_CONFIG_PATH=$M/lib/pkgconfig:/usr/lib/amd64/pkgconfig:/usr/share/pkgconfig
export CC="gcc -m64" CPP="gcc -m64 -E -std=gnu99"
export CFLAGS="-O2 -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration"
export CPPFLAGS="-DSUNSOFT -DTSOL -I/usr/include/pixman-1 -I/usr/include/X11/dri"
export LDFLAGS="-L$P/lib -Wl,-R$P/lib -Wl,-R$M/lib -lm"
export XSERVERCFLAGS_CFLAGS="-DHAS_FCHOWN -DHAS_STICKY_DIR_BIT -D_REENTRANT -D_POSIX_PTHREAD_SEMANTICS -DXTHREADS -DXUSE_MTSAFE_API"
export ac_cv_prog_cc_c23=no ac_cv_func_epoll_ctl=no ac_cv_func_epoll_create1=no
./configure --prefix=$P --disable-dependency-tracking --disable-install-setuid \
    --disable-static --disable-unit-tests --disable-xwin --disable-xnest --disable-selective-werror \
    --disable-systemd-logind --disable-input-thread --disable-dmx --enable-dri \
    --enable-dri2 --enable-dri3 --enable-glamor --enable-glx --disable-kdrive \
    --disable-xephyr --enable-shared --enable-xcsecurity --enable-xdm-auth-1 \
    --enable-xdmcp --with-default-font-path='catalogue:/etc/X11/fontpath.d' \
    --with-default-xkb-model=pc105 --with-log-dir=/var/log \
    --with-module-dir=$P/lib/xorg/modules --with-os-name="$(uname -srm)" \
    --with-vendor-name="Project OpenIndiana" --with-xkb-output=/var/run/xkb \
    --with-xkb-bin-directory=/usr/bin --with-xkb-path=/usr/share/X11/xkb
X="-Wl,-M,$O/mapfile-Xorg-externs.i386"
gmake -j$(psrinfo | wc -l) XORG_EXTERNS_FLAG="$X" LD_SHARED_OPTIONS="-M $O/mapfile-Xorg-externs.i386" SERVERMOD_SUBDIR=amd64
gmake -k install SERVERMOD_SUBDIR=amd64 || true	# docs fail to install without xsltproc the binaries get checked below
# the oi makefiles skip installing some stuff with SERVERMOD_SUBDIR so put them there by hand
B=$PWD
mkdir -p $P/bin $P/lib/xorg/modules/amd64 $P/lib/xorg/modules/drivers/amd64 $P/lib/xorg/modules/extensions/amd64
cp hw/xfree86/Xorg $P/bin/Xorg
cp hw/xfree86/glamor_egl/.libs/libglamoregl.so $P/lib/xorg/modules/amd64/
cp hw/xfree86/drivers/modesetting/.libs/modesetting_drv.so $P/lib/xorg/modules/drivers/amd64/
cp hw/xfree86/dixmods/.libs/libglx.so $P/lib/xorg/modules/extensions/amd64/
# the mesa 26 libdrm has to win over the oi copy in /usr/lib/xorg/amd64
elfedit -e "dyn:runpath $M/lib:$P/lib:/usr/lib/xorg/amd64:/usr/gcc/14/lib/amd64:/usr/lib/64" $P/bin/Xorg
ldd $P/bin/Xorg | grep libdrm | grep -q $M/lib
cd / && gtar czf /var/tmp/xorg-glamor-oi.tgz opt/xorg-glamor
echo OI-XORG-OK
