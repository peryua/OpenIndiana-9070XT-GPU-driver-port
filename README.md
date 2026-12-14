openindiana 9070xt gpu driver port  

amdgpu driver for the amd radeon rx 9070 xt on openindiana aka illumos  
its the openbsd 8.0 drm code amdgpu ttm scheduler and drm core  
running on illumos through a shim layer same idea as my netbsd port  

what works and what doesnt  
the driver loads modesetting works and x runs on it with both monitors  
glxgears and games run with llvmpipe aka software opengl  
the gpu itself cant run command buffers yet the ib test fails so glamor and  
radeonsi dont work yet thats the next thing to fix  
only tested on my 9070 xt  

how it works  

drm is the openbsd drm tree with the illumos changes  
include/illumos/obsd.h gets force included into every file and maps the openbsd  
kernel api mutex rwlock malloc timeout and so on to illumos stuff  
illumos_sched.c does locks and sleep wakeup on illumos condvars  
illumos_task.c does task queues timeouts malloc pools and firmware loading  
illumos_bus.c does bus_space bus_dma and vm_page with ddi_dma and gfx_private  
illumos_devmap.c maps gem and ttm buffers into programs with devmap  
illumos_dmabuf.c gives dma-buf fds for prime  
amdgpu_drv.c has the ddi driver part dev_ops cb_ops modlinkage  
nothing touches the gpu at boot the gpu init runs on the first open of  
/dev/dri/card0 when x starts so a gpu bug cant stop the box from booting  
the dc display math uses sse and runs inside illumos kfpu regions  
firmware gets loaded from /lib/firmware/amdgpu  
userland has the mesa 26 libdrm libepoxy and xorg 1.19.7 with glamor builds  
drm ioctls use the bsd encoding cuz the illumos one only has 8 bits of size  
so libdrm and mesa get patched for that  
usbkbm is a separate fix for nkro usb keyboards like the corsair k60 that  
stock illumos cant type on skip it if your keyboard works  

how to put it into an openindiana install  

everything runs as root on openindiana hipster  
you need gcc 14 gmake python 3.14 and git  

1 build the kernel module from the repo root  
&nbsp;&nbsp;gmake -j16 -f tools/Makefile amdgpu  
&nbsp;&nbsp;it ends up as ./amdgpu  

2 get linux-firmware from git.kernel.org you need its amdgpu dir  

3 build mesa libdrm and libepoxy this takes a while  
&nbsp;&nbsp;sh userland/oi-mesa-build.sh  

4 clone oi-userland from github.com/OpenIndiana/oi-userland and build x  
&nbsp;&nbsp;sh userland/oi-xorg-build.sh /path/to/oi-userland/components/x11/xorg-server  

5 install everything into a new boot environment called amdgpu  
&nbsp;&nbsp;sh userland/install-oi.sh ./amdgpu /path/to/linux-firmware/amdgpu  

6 reboot log in and run startx  

the boot environment you had before stays in the loader menu under  
select boot environment so if something breaks just boot that one  
startx uses the gpu x only when /dev/dri/card0 is there otherwise the normal oi x  
your old .xserverrc gets saved as .xserverrc.fb-only  

for the keyboard fix see usbkbm/build.sh you need the usb headers from illumos-gate  
then copy the usbkbm file to /kernel/drv/amd64/usbkbm and run bootadm update-archive  

license  
the illumos glue is cddl 1.0 see LICENSE  
every other file keeps the license at its top mostly mit  

<img src="screenshot.png">

screenshot
