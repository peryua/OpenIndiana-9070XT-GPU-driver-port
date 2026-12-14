#!/bin/sh
# builds mesa 26.3.2 radeonsi glx egl gbm with llvm 21 plus patched libdrm 2.4.134
# and libepoxy into /opt/mesa26 and packs it as /var/tmp/mesa26-oi.tgz
# run as root on openindiana from this dir
set -ex
D=$(cd "$(dirname "$0")" && pwd)
P=/opt/mesa26
pkg install -q developer/clang-21 developer/build/meson developer/build/ninja \
    library/python/mako-314 library/python/pyyaml-314 library/python/packaging-314 \
    developer/parser/bison developer/lexer/flex x11/header/x11-protocols developer/build/pkg-config || [ $? -eq 4 ]
mkdir -p /var/tmp/mb && cd /var/tmp/mb
[ -f mesa.tar.xz ] || curl -fLo mesa.tar.xz https://archive.mesa3d.org/mesa-26.3.2.tar.xz
[ -f libdrm.tar.xz ] || curl -fLo libdrm.tar.xz https://dri.freedesktop.org/libdrm/libdrm-2.4.134.tar.xz
[ -f libepoxy.tar.gz ] || curl -fLo libepoxy.tar.gz https://github.com/anholt/libepoxy/archive/refs/tags/1.5.10.tar.gz
[ "$(digest -a sha256 mesa.tar.xz)" = a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d ]
# oi has libdrm 2.4.109 and mesa 26 wants newer so build 2.4.134 into the same prefix
[ "$(digest -a sha256 libdrm.tar.xz)" = ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95 ]
[ -f $P/lib/pkgconfig/libdrm.pc ] || { rm -rf libdrm-2.4.134 && xz -dc libdrm.tar.xz | gtar xf -
python3.14 $D/drm-ioc-illumos.py libdrm-2.4.134/include/drm/drm.h libdrm-2.4.134/xf86drm.h
(cd libdrm-2.4.134 && python3.14 $D/libdrm-bsd.py)	# drmGetDevice2 for the port same as netbsd
(cd libdrm-2.4.134 && meson setup build --prefix=$P -Damdgpu=enabled -Dradeon=disabled \
    -Dintel=disabled -Dnouveau=disabled -Dvmwgfx=disabled -Dtests=false \
    -Dman-pages=disabled -Dvalgrind=disabled -Dc_link_args=-Wl,-R$P/lib && ninja -C build install); }
rm -rf mesa-26.3.2 && xz -dc mesa.tar.xz | gtar xf -
cd mesa-26.3.2
python3.14 $D/mesa-netbsd.py	# loader amdgpu to radeonsi and no fatal drmGetDevice2
python3.14 $D/drm-ioc-illumos.py include/drm-uapi/drm.h
sh $D/oi-mesa-patches.sh
export PATH=/usr/clang/21/bin:$PATH
# illumos posix getpwuid_r and builtin alloca cuz alloca.h isnt everywhere
OIC="-D_POSIX_PTHREAD_SEMANTICS -D__EXTENSIONS__ -Dalloca=__builtin_alloca"
export PKG_CONFIG_PATH=$P/lib/pkgconfig:$P/lib/amd64/pkgconfig:/usr/lib/amd64/pkgconfig:/usr/share/pkgconfig
meson setup build --prefix=$P --buildtype=release \
    -Dc_args="$OIC -Wno-error=incompatible-pointer-types" -Dcpp_args="$OIC" \
    -Dgallium-drivers=radeonsi,llvmpipe -Dvulkan-drivers= -Dplatforms=x11 \
    -Dglx=dri -Degl=enabled -Dgbm=enabled -Dgles1=disabled -Dgles2=enabled \
    -Dllvm=enabled -Dshared-llvm=enabled -Dvideo-codecs= -Dvalgrind=disabled \
    -Dlibunwind=disabled -Dlmsensors=disabled -Dzstd=disabled \
    -Dc_link_args="-Wl,-R$P/lib -Wl,-R/usr/clang/21/lib" \
    -Dcpp_link_args="-Wl,-R$P/lib -Wl,-R/usr/clang/21/lib"
ninja -C build -j$(psrinfo | wc -l)
ninja -C build install
# libepoxy next to mesa glamor uses it and the oi libepoxy dlopens libEGL.so.1 from
# /usr/lib/64 thats the old oi mesa and x segfaults on the 9070 xt with it this one finds /opt/mesa26 first
cd /var/tmp/mb
[ "$(digest -a sha256 libepoxy.tar.gz)" = a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15 ]
rm -rf libepoxy-1.5.10 && gtar xzf libepoxy.tar.gz
(cd libepoxy-1.5.10 && meson setup build --prefix=$P -Dtests=false -Ddocs=false -Dx11=true -Degl=yes -Dglx=yes \
    -Dc_link_args=-Wl,-R$P/lib && ninja -C build install)
cd / && gtar czf /var/tmp/mesa26-oi.tgz opt/mesa26
echo OI-MESA-OK
