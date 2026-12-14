#!/bin/sh
# illumos fixes for mesa 26.3.2 run it in the source dir running it twice is fine
set -e
# gcc builtins instead of the old solaris atomics path it lacks newer helpers
sed -i 's/^#if defined(__sun)$/#if 0 \/* illumos: use the gcc builtins *\//' src/util/u_atomic.h
# no pthread_getcpuclockid on illumos its only used for thread cpu time stats
grep -q 'managarm__) && !defined(__sun)' src/util/u_thread.c || \
sed -i 's/#if defined(HAVE_PTHREAD) \&\& !defined(__APPLE__) \&\& !defined(__HAIKU__) \&\& !defined(__managarm__)$/& \&\& !defined(__sun)/' src/util/u_thread.c
# xxhash some illumos header makes c++ files look like c11 so keep _Alignas _Static_assert to c
grep -q '!defined(__cplusplus) && defined(__STDC_VERSION__)' src/util/xxhash.h || \
sed -i 's/defined(__STDC_VERSION__) \&\& (__STDC_VERSION__ >= 201112L)/!defined(__cplusplus) \&\& &/' src/util/xxhash.h
# libsync.h uses _IOWR without sys/ioccom.h glibc pulls it in illumos doesnt
for f in src/util/libsync.h /opt/mesa26/include/libsync.h; do
	[ -f $f ] && ! grep -q 'illumos: _IOWR' $f && \
	sed -i '1i\
#ifdef __sun	/* illumos: _IOWR */\
#include <sys/ioccom.h>\
#endif' $f
done
true
