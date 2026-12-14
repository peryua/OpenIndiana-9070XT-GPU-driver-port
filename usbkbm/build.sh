#!/bin/sh
# builds the patched usbkbm module like illumos does with ld -r and the misc deps
# run on oi in a dir with usbkbm.c usbkbm.h and the illumos-gate
# usr/src/uts/common/sys/usb headers copied to ./inc/sys/usb
set -e
mkdir -p inc/sys/usb/clients/usbkbm
cp usbkbm.h inc/sys/usb/clients/usbkbm/usbkbm.h
gcc -m64 -O2 -std=gnu99 -D_KERNEL -D_SYSCALL32 -D_DDI_STRICT -D_ELF64 \
	-mcmodel=kernel -mno-red-zone -ffreestanding -fno-builtin -fno-strict-aliasing \
	-fno-asynchronous-unwind-tables -fno-omit-frame-pointer \
	-mno-mmx -mno-sse -mno-sse2 -mno-avx \
	-Wall -Wno-unused -Werror=implicit-function-declaration \
	-Iinc -c usbkbm.c -o usbkbm.o
/usr/bin/ld -r -dy -N misc/usba -N misc/kbtrans -N misc/hidparser -o usbkbm usbkbm.o
elfdump -d usbkbm | grep NEEDED
ls -l usbkbm
