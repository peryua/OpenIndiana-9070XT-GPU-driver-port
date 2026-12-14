#!/usr/bin/env python3
# gives drm ioctls the bsd encoding with 13 bit size on illumos in the kernel and
# userland copies of drm.h and xf86drm.h illumos sys/ioccom.h only keeps
# 8 bits of size and that would break drm structs bigger than 255 bytes
import sys

DRM_H_OLD = '''#define DRM_IOCTL_BASE			'd'
#define DRM_IO(nr)			_IO(DRM_IOCTL_BASE,nr)'''
DRM_H_NEW = '''#define DRM_IOCTL_BASE			'd'
#if defined(__sun) || defined(__illumos__)
/* bsd ioctl layout 13 bit size same in the kernel driver and libdrm */
#define DRM_IOC_BSD(io, nr, len) \\
	((int)((io) | (((unsigned)(len) & 0x1fff) << 16) | (DRM_IOCTL_BASE << 8) | (nr)))
#define DRM_IO(nr)			DRM_IOC_BSD(0x20000000U, nr, 0)
#define DRM_IOR(nr,type)		DRM_IOC_BSD(0x40000000U, nr, sizeof(type))
#define DRM_IOW(nr,type)		DRM_IOC_BSD(0x80000000U, nr, sizeof(type))
#define DRM_IOWR(nr,type)		DRM_IOC_BSD(0xc0000000U, nr, sizeof(type))
#else
#define DRM_IO(nr)			_IO(DRM_IOCTL_BASE,nr)'''
DRM_H_END_OLD = '#define DRM_IOWR(nr,type)		_IOWR(DRM_IOCTL_BASE,nr,type)'
DRM_H_END_NEW = '#define DRM_IOWR(nr,type)		_IOWR(DRM_IOCTL_BASE,nr,type)\n#endif'

XF_OLD = '''#include <sys/ioccom.h>
#define DRM_IOCTL_NR(n)         ((n) & 0xff)
#define DRM_IOC_VOID            IOC_VOID
#define DRM_IOC_READ            IOC_OUT
#define DRM_IOC_WRITE           IOC_IN
#define DRM_IOC_READWRITE       IOC_INOUT
#define DRM_IOC(dir, group, nr, size) _IOC(dir, group, nr, size)'''
XF_NEW = '''#include <sys/ioccom.h>
#define DRM_IOCTL_NR(n)         ((n) & 0xff)
#if defined(__sun)
/* BSD ioctl layout (13-bit size), as the illumos amdgpu port decodes it */
#define DRM_IOC_VOID            0x20000000U
#define DRM_IOC_READ            0x40000000U
#define DRM_IOC_WRITE           0x80000000U
#define DRM_IOC_READWRITE       0xc0000000U
#define DRM_IOC(dir, group, nr, size) \\
	((int)((dir) | (((unsigned)(size) & 0x1fff) << 16) | ((group) << 8) | (nr)))
#else
#define DRM_IOC_VOID            IOC_VOID
#define DRM_IOC_READ            IOC_OUT
#define DRM_IOC_WRITE           IOC_IN
#define DRM_IOC_READWRITE       IOC_INOUT
#define DRM_IOC(dir, group, nr, size) _IOC(dir, group, nr, size)
#endif'''

for path in sys.argv[1:]:
    s = open(path).read()
    if 'DRM_IOC_BSD' in s or '0x1fff) << 16) | ((group)' in s:
        continue
    if path.endswith('xf86drm.h'):
        if XF_OLD not in s:
            sys.exit(path + ': context not found')
        s = s.replace(XF_OLD, XF_NEW, 1)
    else:
        if DRM_H_OLD not in s or DRM_H_END_OLD not in s:
            sys.exit(path + ': context not found')
        s = s.replace(DRM_H_OLD, DRM_H_NEW, 1).replace(DRM_H_END_OLD, DRM_H_END_NEW, 1)
    open(path, 'w').write(s)
    print('patched', path)
