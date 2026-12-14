/*
 * openbsd kernel api that the openbsd drm amdgpu code uses but on illumos
 * force included into every file of the port like obsd.h in the netbsd port
 * the code for it is in ../../illumos_*.c
 */
#ifndef _ILLUMOS_OBSD_H_
#define _ILLUMOS_OBSD_H_

#include <sys/types.h>
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/errno.h>
#include <sys/kmem.h>
#include <sys/ksynch.h>
#include <sys/mutex.h>
#include <sys/condvar.h>
#include <sys/thread.h>
#include <sys/proc.h>
#include <sys/cred.h>
#include <sys/atomic.h>
#include <sys/byteorder.h>
#include <sys/time.h>
#include <sys/cmn_err.h>
#include <sys/ddi.h>
#include <sys/sunddi.h>
#include <sys/disp.h>
#include <sys/taskq.h>
#include <sys/list.h>
#include <sys/pool.h>
#include <sys/poll.h>
#include <sys/queue.h>
#include <sys/x86_archext.h>
#include <vm/hat.h>
#include <vm/as.h>
#include <vm/seg_kmem.h>
#include <sys/vmem.h>
#include <sys/cpuvar.h>
#include <sys/uadmin.h>
#include <sys/signal.h>
#include <sys/debug.h>
#include <sys/sysmacros.h>
#include <sys/stdbool.h>
#include <sys/inttypes.h>
#include <sys/limits.h>

/*
 * illumos already has struct mutex aka kmutex_t and struct task for projects
 * every later use of these names in the port means the openbsd ones
 */
#define mutex	obsd_mutex
#define task	obsd_task

/* ---- basic bsd types illumos names differently ---- */
typedef uint64_t	paddr_t;
typedef uint64_t	psize_t;
typedef uintptr_t	vaddr_t;
typedef size_t		vsize_t;
typedef int64_t		voff_t;
typedef int		vm_prot_t;
typedef int		vm_fault_t;
typedef uint32_t	pcireg_t;
typedef char		*caddr_t_obsd;
typedef unsigned long	u_long;
typedef unsigned int	u_int;
typedef unsigned short	u_short;
typedef unsigned char	u_char;
typedef uint64_t	pgoff_t;
typedef uint8_t		u_int8_t;
typedef uint16_t	u_int16_t;
typedef uint32_t	u_int32_t;
typedef uint64_t	u_int64_t;
typedef char		*caddr_t_unused;

#include "illumos_vm.h"

#define KASSERT(x)		ASSERT(x)
#define PAGE_SIZE		4096	/* a constant cuz illumos PAGESIZE isnt one in the kernel */
#define PAGE_MASK		(PAGE_SIZE - 1)
#define ELAST			255
#define VM_MIN_ADDRESS		((vaddr_t)0)
#define VM_MAXUSER_ADDRESS	((vaddr_t)USERLIMIT)
/* threads the openbsd netbsd code says struct lwp and curlwp */
#define lwp			_kthread
#define SMT_PAUSE()		__asm volatile("pause" ::: "memory")
#define sigispending(t, s)	(issig(JUSTLOOKING) != 0)
#define RB_HALT			0x08
#define RB_POWERDOWN		0x4000
#define RB_NOSYNC		0x04
/* pgprot_t cache mode bits our devmap and kernel mappings understand */
#define PMAP_NOCACHE		0x100
#define PMAP_WRITE_COMBINE	0x200
#define PMAP_WC			PMAP_WRITE_COMBINE
#define PMAP_DEVICE		0

static inline void
nanouptime(struct timespec *ts)
{
	hrtime_t t = gethrtime();
	ts->tv_sec = t / NANOSEC;
	ts->tv_nsec = t % NANOSEC;
}
#define getnanouptime(ts)	nanouptime(ts)
#define nanotime(ts)		gethrestime(ts)
#define getnanotime(ts)		gethrestime(ts)

/* openbsd pool with the netbsd argument order in this tree on kmem caches */
#define PR_WAITOK	0x01
#define PR_NOWAIT	0x02
#define PR_ZERO		0x04
/* illumos has struct pool and pool_init for resource pools */
#define pool		obsd_pool
#define pool_init	obsd_pool_init
#define pool_destroy	obsd_pool_destroy
#define pool_get	obsd_pool_get
#define pool_put	obsd_pool_put
struct pool { kmem_cache_t *pr_cache; size_t pr_size; };
void	pool_init(struct pool *, size_t, unsigned int, unsigned int, int, const char *, void *, int);
void	pool_destroy(struct pool *);
void	*pool_get(struct pool *, int);
void	pool_put(struct pool *, void *);
#define KASSERTMSG(x, ...)	ASSERT(x)
#define __CONCAT(a, b)		a##b
#define TRUE			1
#define FALSE			0
#define MDF_WRITECOMBINE	0x01
#define knote_locked(kl, hint)	((void)0)
#define NOTE_CHANGE		0
/* kernel fpu use for the dc display math with illumos kfpu */
#define KFPU_NO_STATE		0x1	/* from sys/kfpu.h 0x2 is KFPU_USE_LWP */
extern void kernel_fpu_begin(void *, uint_t);
extern void kernel_fpu_end(void *, uint_t);
#define fpu_kernel_enter()	do { kpreempt_disable(); kernel_fpu_begin(NULL, KFPU_NO_STATE); } while (0)
#define fpu_kernel_exit()	do { kernel_fpu_end(NULL, KFPU_NO_STATE); kpreempt_enable(); } while (0)
/* netbsd lwp field names this tree uses */
#define l_proc			t_procp
#define l_lid			t_tid
/* process name and id for drm messages */
#define p_comm			p_user.u_comm
#define p_pid			p_pidp->pid_id
#define wbinvd_on_all_cpus()	__asm volatile("wbinvd" ::: "memory")	/* lazy fix this cpu only */
#define wbinvd()		__asm volatile("wbinvd" ::: "memory")
#define vm_map_min(m)		((vaddr_t)kernelheap)
#define vm_map_max(m)		((vaddr_t)ekernelheap)
#define kernel_map		(&kas)
#define USEC_TO_TIMEVAL(us, tv) do {			\
	(tv)->tv_sec = (us) / 1000000;			\
	(tv)->tv_usec = (us) % 1000000;			\
} while (0)
#define spltty()		0
#define IOCPARM_LEN(x)		(((x) >> 16) & 0x1fff)
#define EJUSTRETURN		(-2)
static inline void
microuptime(struct timeval *tv)
{
	hrtime_t t = gethrtime();
	tv->tv_sec = t / NANOSEC;
	tv->tv_usec = (t % NANOSEC) / 1000;
}
#define getmicrouptime(tv)	microuptime(tv)
#define pmap_page_protect(pg, prot)	do { } while (0)
#define CPUID_LEAF(leaf, sub, a, b, c, d) \
	__asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(sub))
static inline void
illumos_pagecopy(struct vm_page *src, struct vm_page *dst)
{
	bcopy(src->kva, dst->kva, PAGE_SIZE);
}
#define splx(s)			((void)(s))
static inline int abs(int x) { return x < 0 ? -x : x; }
static inline char *
strnstr(const char *s, const char *find, size_t slen)
{
	size_t len = strlen(find);

	if (len == 0)
		return (char *)s;
	for (; slen >= len && *s != '\0'; s++, slen--)
		if (*s == *find && strncmp(s, find, len) == 0)
			return (char *)s;
	return NULL;
}
#define suser(t)		(crgetuid(CRED()) == 0 ? 0 : EPERM)

#define PROT_NONE	0x0
#define PROT_READ	0x1
#define PROT_WRITE	0x2
#define PROT_EXEC	0x4

#ifndef PAGE_SHIFT
#define PAGE_SHIFT	12
#endif
#define atop(x)		((uint64_t)(x) >> PAGE_SHIFT)
#define ptoa(x)		((uint64_t)(x) << PAGE_SHIFT)
#define round_page(x)	(((x) + 4095) & ~(uint64_t)4095)
#define trunc_page(x)	((x) & ~(uint64_t)4095)
#define nitems(a)	(sizeof(a) / sizeof((a)[0]))
#define __arraycount(a)	nitems(a)
#define __predict_true(x)	__builtin_expect(!!(x), 1)
#define __predict_false(x)	__builtin_expect(!!(x), 0)
#define __kprintf__	__printf__

/* ---- time ---- */
#define INFSLP			UINT64_MAX
#define SEC_TO_NSEC(s)		((uint64_t)(s) * 1000000000ULL)
#define MSEC_TO_NSEC(ms)	((uint64_t)(ms) * 1000000ULL)
#define USEC_TO_NSEC(us)	((uint64_t)(us) * 1000ULL)
#define TIMESPEC_TO_NSEC(ts)	((uint64_t)(ts)->tv_sec * 1000000000ULL + (ts)->tv_nsec)
#define nsecuptime()		((uint64_t)gethrtime())
#define getnsecuptime()		((uint64_t)gethrtime())
#define gettime()		((time_t)ddi_get_time())
#define getuptime()		((time_t)(gethrtime() / 1000000000LL))
#define getticks()		((int)ddi_get_lbolt())

/* nanoseconds to clock ticks for cv_reltimedwait 0 means forever */
static inline clock_t
illumos_nsec2ticks(uint64_t ns)
{
	if (ns == INFSLP)
		return 0;
	return drv_usectohz(ns / 1000) + 1;
}

/* ---- mutex openbsd struct mutex on an illumos kmutex ---- */
struct mutex {
	kmutex_t		mtx_lock;
	int			mtx_ipl;
	volatile uint_t		mtx_state;	/* 0 none 1 busy 2 ready */
};
#define MUTEX_INITIALIZER(ipl)	{ .mtx_ipl = (ipl), .mtx_state = 0 }
#define IPL_NONE	0
#define IPL_TTY		1
#define IPL_VM		1
#define IPL_BIO		1
#define IPL_NET		1
#define IPL_HIGH	2
#define IPL_MPFLOOR	1

void	illumos_mtx_lazyinit(struct mutex *);
void	illumos_mtx_init(struct mutex *, int);
#define mtx_init(m, ipl)	illumos_mtx_init((m), (ipl))
#define mtx_init_flags(m, ipl, n, f)	illumos_mtx_init((m), (ipl))

static inline kmutex_t *
illumos_mtx(struct mutex *m)
{
	if (__predict_false(m->mtx_state != 2))
		illumos_mtx_lazyinit(m);
	return &m->mtx_lock;
}
#define mtx_enter(m)		mutex_enter(illumos_mtx(m))
#define mtx_enter_try(m)	mutex_tryenter(illumos_mtx(m))
#define mtx_leave(m)		mutex_exit(&(m)->mtx_lock)
#define mtx_owned(m)		((m)->mtx_state == 2 && MUTEX_HELD(&(m)->mtx_lock))
#define MUTEX_ASSERT_LOCKED(m)	ASSERT(mtx_owned(m))
#define MUTEX_ASSERT_UNLOCKED(m) ASSERT(!mtx_owned(m))

/* sleep wakeup on an address illumos only has condvars see illumos_sched.c */
#define PCATCH		0x100
#define PNORELOCK	0x200
#define PWAIT		0
#define PZERO		0
#define PPAUSE		0
int	msleep_nsec(const volatile void *, struct mutex *, int, const char *, uint64_t);
int	tsleep_nsec(const volatile void *, int, const char *, uint64_t);
#define msleep(ident, m, prio, wmesg, timo) \
	msleep_nsec((ident), (m), (prio), (wmesg), (timo) ? (uint64_t)(timo) * (1000000000ULL / hz) : INFSLP)
#define tsleep(ident, prio, wmesg, timo) \
	tsleep_nsec((ident), (prio), (wmesg), (timo) ? (uint64_t)(timo) * (1000000000ULL / hz) : INFSLP)
void	wakeup(const volatile void *);
#define wakeup_one(ident)	wakeup(ident)
extern int nowake;
#ifndef ERESTART
#define ERESTART	91
#endif
#ifndef EWOULDBLOCK
#define EWOULDBLOCK	EAGAIN
#endif

/* ---- rwlock aka the linux mutex that can sleep ---- */
struct rwlock {
	kmutex_t		rwl_lk;
	kcondvar_t		rwl_cv;
	kthread_t		*rwl_owner;
	uint_t			rwl_readers;
	const char		*rwl_name;
	volatile uint_t		rwl_state;
};
#define RWLOCK_INITIALIZER(name)	{ .rwl_name = (name), .rwl_state = 0 }
#define RW_WRITE		0x0001UL
#define RW_READ			0x0002UL
#define RW_DOWNGRADE		0x0004UL
#define RW_OPMASK		0x0007UL
#define RW_INTR			0x0010UL
#define RW_SLEEPFAIL		0x0020UL
#define RW_NOSLEEP		0x0040UL
#define RW_RECURSEFAIL		0x0080UL
#define RW_DUPOK		0x0100UL
#define RW_WRITE_OTHER		0x0100UL
#define RWL_NOWITNESS		0
#define RWL_DUPOK		0
void	orw_init_flags(struct rwlock *, const char *, int);
#define orw_init(rwl, name)	orw_init_flags((rwl), (name), 0)
int	orw_enter(struct rwlock *, int);
void	orw_exit(struct rwlock *);
int	orw_status(struct rwlock *);
#define orw_enter_write(rwl)	((void)orw_enter((rwl), RW_WRITE))
#define orw_enter_read(rwl)	((void)orw_enter((rwl), RW_READ))
#define orw_exit_write(rwl)	orw_exit(rwl)
#define orw_exit_read(rwl)	orw_exit(rwl)
#define rw_assert_wrlock(rwl)	ASSERT(orw_status(rwl) == RW_WRITE)
#define rw_assert_unlocked(rwl)	ASSERT(orw_status(rwl) == 0)
int	rwsleep_nsec(const volatile void *, struct rwlock *, int, const char *, uint64_t);

/* ---- linux task states see illumos_sched.c ---- */
void	sleep_setup(const volatile void *, int, const char *);
int	sleep_finish(uint64_t, int);
int	illumos_sleeping(kthread_t *);
void	illumos_unsleep(kthread_t *);
int	wakeup_proc(kthread_t *);
#define curlwp		curthread
#define nbsd_sleeping	illumos_sleeping
#define nbsd_unsleep	illumos_unsleep

/* ---- malloc with a size header so free works with the openbsd size 0 ---- */
#define M_DRM		0
#define M_DEVBUF	0
#define M_TEMP		0
#define M_CANFAIL	0
#define M_WAITOK	0x0001
#define M_NOWAIT	0x0002
#define M_ZERO		0x0008
void	*illumos_malloc(size_t, int);
void	illumos_free(void *);
static inline void *malloc(size_t size, int type, int flags) { return illumos_malloc(size, flags); }
static inline void free(void *addr, int type, size_t size) { if (addr != NULL) illumos_free(addr); }
static inline void *
mallocarray(size_t n, size_t size, int type, int flags)
{
	if (size != 0 && n > SIZE_MAX / size)
		return NULL;
	return illumos_malloc(n * size, flags);
}

/* ---- byte order bits ---- */
#define htole16(x)	LE_16(x)
#define htole32(x)	LE_32(x)
#define htole64(x)	LE_64(x)
#define le16toh(x)	LE_16(x)
#define le32toh(x)	LE_32(x)
#define le64toh(x)	LE_64(x)
#define htobe16(x)	BE_16(x)
#define htobe32(x)	BE_32(x)
#define htobe64(x)	BE_64(x)
#define be16toh(x)	BE_16(x)
#define be32toh(x)	BE_32(x)
#define be64toh(x)	BE_64(x)
#define letoh16(x)	le16toh(x)
#define letoh32(x)	le32toh(x)
#define letoh64(x)	le64toh(x)
#define betoh16(x)	be16toh(x)
#define betoh32(x)	be32toh(x)
#define betoh64(x)	be64toh(x)
#define lemtoh16(p)	le16toh(*(const volatile uint16_t *)(p))
#define lemtoh32(p)	le32toh(*(const volatile uint32_t *)(p))
#define lemtoh64(p)	le64toh(*(const volatile uint64_t *)(p))
#define htolem16(p, v)	(*(volatile uint16_t *)(p) = htole16(v))
#define htolem32(p, v)	(*(volatile uint32_t *)(p) = htole32(v))
#define htolem64(p, v)	(*(volatile uint64_t *)(p) = htole64(v))
#define bswap16(x)	__builtin_bswap16(x)
#define bswap32(x)	__builtin_bswap32(x)
#define bswap64(x)	__builtin_bswap64(x)
#define swap16(x)	bswap16(x)
#define swap32(x)	bswap32(x)
#define swap64(x)	bswap64(x)
static inline int fls32(uint32_t x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int fls64(uint64_t x) { return x ? 64 - __builtin_clzll(x) : 0; }
#define fls(x)		fls32((uint32_t)(x))
#define flsl(x)		fls64((uint64_t)(x))

/* ---- atomics with openbsd names using illumos atomic_ops in the kernel ---- */
#define atomic_setbits_int(p, b)	atomic_or_uint((volatile uint_t *)(p), (b))
#define atomic_clearbits_int(p, b)	atomic_and_uint((volatile uint_t *)(p), ~(uint_t)(b))
#define atomic_inc_int(p)		atomic_inc_uint((volatile uint_t *)(p))
#define atomic_dec_int(p)		atomic_dec_uint((volatile uint_t *)(p))
#define atomic_inc_int_nv(p)		atomic_inc_uint_nv((volatile uint_t *)(p))
#define atomic_dec_int_nv(p)		atomic_dec_uint_nv((volatile uint_t *)(p))
#define atomic_add_int_nv(p, v)		atomic_add_int_nv((volatile uint_t *)(p), (v))
#define atomic_sub_int(p, v)		atomic_add_int((volatile uint_t *)(p), -(int)(v))
#define atomic_sub_int_nv(p, v)		atomic_add_int_nv((volatile uint_t *)(p), -(int)(v))
#define atomic_inc_long(p)		atomic_inc_ulong((volatile ulong_t *)(p))
#define atomic_dec_long(p)		atomic_dec_ulong((volatile ulong_t *)(p))
#define atomic_inc_long_nv(p)		atomic_inc_ulong_nv((volatile ulong_t *)(p))
#define atomic_dec_long_nv(p)		atomic_dec_ulong_nv((volatile ulong_t *)(p))
#define atomic_cas_uint(p, o, n)	atomic_cas_uint((volatile uint_t *)(p), (o), (n))
#define membar_producer()		membar_producer()
#define membar_consumer()		membar_consumer()
#define membar_datadep_consumer()	membar_consumer()
#define membar_release()		membar_exit()
#define membar_acquire()		membar_enter()
#define __membar(x)			__asm volatile(x ::: "memory")
#define READ_ONCE(x) ({ typeof(x) __tmp = *(volatile typeof(x) *)&(x); __tmp; })
#define WRITE_ONCE(x, val) ({ typeof(x) __tmp = (val); *(volatile typeof(x) *)&(x) = __tmp; __tmp; })

/* ---- random cpu ---- */
#define arc4random()		((uint32_t)random_get_pseudo_u32())
extern uint32_t random_get_pseudo_u32(void);
void	arc4random_buf(void *, size_t);
#define arc4random_uniform(n)	(arc4random() % (n))
#define CPU_BUSY_CYCLE()	SMT_PAUSE()
#define sched_pause(f)		kpreempt(KPREEMPT_SYNC)
#define preempt_needed()	(CPU->cpu_runrun || CPU->cpu_kprunrun)
#define assertwaitok()		ASSERT(!servicing_interrupt())
#define cold			0	/* attach happens when the system is already up */
#define hz			drv_usectohz(1000000)

/* openbsd task and timeout see illumos_task.c */
#include <sys/task_obsd.h>
#include <sys/timeout_obsd.h>

/* illumos sys/list.h has its own list_move_tail */
#define list_move_tail	linux_list_move_tail
/* guard mutex pastes class_##mutex after our rename */
#define class_obsd_mutex_t		class_mutex_t
#define class_obsd_mutex_constructor	class_mutex_constructor
#define class_obsd_mutex_destructor	class_mutex_destructor

/* kqueue and select bits the drm structs embed no kqueue on illumos */
struct klist { int kl_dummy; };
struct selinfo { struct pollhead si_ph; };
#define selnotify(sip, ev, kn)	pollwakeup(&(sip)->si_ph, POLLIN | POLLRDNORM)

/* the uvm pager hooks gem and ttm implement illumos_devmap.c calls them */
struct uvm_object;
struct uvm_faultinfo;
struct vm_map_entry;
struct uvm_pagerops {
	void	(*pgo_reference)(struct uvm_object *);
	void	(*pgo_detach)(struct uvm_object *);
	int	(*pgo_fault)(struct uvm_faultinfo *, vaddr_t, struct vm_page **, int, int, vm_prot_t, int);
};
struct uvm_object {
	const struct uvm_pagerops *pgops;
	kmutex_t	*vmobjlock;
	int		uo_refs;
	void		*uo_maps;	/* devmap handles on this object see illumos_devmap.c */
};
void	uvm_obj_init(struct uvm_object *, const struct uvm_pagerops *, bool, int);
void	uvm_obj_destroy(struct uvm_object *, bool);
struct vm_page	*uvm_atopg(vaddr_t);
struct uvm_object	*uao_create(vsize_t, int);
void	uao_detach(struct uvm_object *);
#define uvm_obj_wire(uobj, s, e, pl)	(ENOMEM)
#define uvm_obj_unwire(uobj, s, e)	do { } while (0)

#endif /* _ILLUMOS_OBSD_H_ */
