/*
 * openbsd locking and sleep stuff for the drm port on illumos
 * struct mutex that inits on first use struct rwlock that can sleep sleep wakeup on
 * an address with hashed condvars and sleep_setup sleep_finish wakeup_proc
 * for the linux task state emulation set_current_state schedule
 * wake_up_process same design as nbsd_sched.c in the netbsd port
 */
#include <sys/types.h>
#include <sys/ksynch.h>
#include <sys/thread.h>
#include <sys/atomic.h>

int nowake;

/* ---- mutex ---- */

void
illumos_mtx_init(struct mutex *m, int ipl)
{
	/*
	 * adaptive kmutex our msi handler runs as an interrupt thread below
	 * LOCK_LEVEL and those can take adaptive mutexes
	 */
	mutex_init(&m->mtx_lock, NULL, MUTEX_DRIVER, NULL);
	m->mtx_ipl = ipl;
	membar_producer();
	m->mtx_state = 2;
}

void
illumos_mtx_lazyinit(struct mutex *m)
{
	if (atomic_cas_uint(&m->mtx_state, 0, 1) == 0) {
		illumos_mtx_init(m, m->mtx_ipl);
		return;
	}
	while (m->mtx_state != 2)
		SMT_PAUSE();
	membar_consumer();
}

/* ---- sleep wakeup on an address ---- */

#define NWAITQ	128

static struct waitq {
	kmutex_t	wq_lock;
	kcondvar_t	wq_cv;
} waitq[NWAITQ];
static volatile uint_t waitq_state;

static void
waitq_init(void)
{
	int i;

	if (__predict_true(waitq_state == 2))
		return;
	if (atomic_cas_uint(&waitq_state, 0, 1) == 0) {
		for (i = 0; i < NWAITQ; i++) {
			mutex_init(&waitq[i].wq_lock, NULL, MUTEX_DRIVER, NULL);
			cv_init(&waitq[i].wq_cv, NULL, CV_DRIVER, NULL);
		}
		membar_producer();
		waitq_state = 2;
		return;
	}
	while (waitq_state != 2)
		SMT_PAUSE();
	membar_consumer();
}

static struct waitq *
waitq_of(const volatile void *ident)
{
	return &waitq[((uintptr_t)ident >> 4) % NWAITQ];
}

/*
 * sleep on ident and drop m if there is one only after we hold the bucket lock
 * so a wakeup between the two cant get lost a wakeup on any ident of the
 * same bucket wakes us too callers check their condition again like on bsd
 */
static int
sleep_on(const volatile void *ident, kmutex_t *m, int prio, uint64_t nsecs)
{
	struct waitq *wq;
	clock_t r;
	int error = 0;

	waitq_init();
	wq = waitq_of(ident);
	mutex_enter(&wq->wq_lock);
	if (m != NULL)
		mutex_exit(m);
	if (nsecs == INFSLP) {
		if (prio & PCATCH) {
			if (cv_wait_sig(&wq->wq_cv, &wq->wq_lock) == 0)
				error = EINTR;
		} else
			cv_wait(&wq->wq_cv, &wq->wq_lock);
	} else {
		clock_t ticks = illumos_nsec2ticks(nsecs);

		if (prio & PCATCH)
			r = cv_reltimedwait_sig(&wq->wq_cv, &wq->wq_lock, ticks,
			    TR_CLOCK_TICK);
		else
			r = cv_reltimedwait(&wq->wq_cv, &wq->wq_lock, ticks,
			    TR_CLOCK_TICK);
		if (r == 0)
			error = EINTR;
		else if (r < 0)
			error = EWOULDBLOCK;
	}
	mutex_exit(&wq->wq_lock);
	if (m != NULL && !(prio & PNORELOCK))
		mutex_enter(m);
	return error;
}

int
msleep_nsec(const volatile void *ident, struct mutex *m, int prio,
    const char *wmesg, uint64_t nsecs)
{
	return sleep_on(ident, m ? illumos_mtx(m) : NULL, prio, nsecs);
}

int
tsleep_nsec(const volatile void *ident, int prio, const char *wmesg,
    uint64_t nsecs)
{
	return sleep_on(ident, NULL, prio, nsecs);
}

void
wakeup(const volatile void *ident)
{
	struct waitq *wq;

	waitq_init();
	wq = waitq_of(ident);
	mutex_enter(&wq->wq_lock);
	cv_broadcast(&wq->wq_cv);
	mutex_exit(&wq->wq_lock);
}

/* ---- rwlock ---- */

static void
orw_ready(struct rwlock *rwl)
{
	if (__predict_true(rwl->rwl_state == 2))
		return;
	if (atomic_cas_uint(&rwl->rwl_state, 0, 1) == 0) {
		mutex_init(&rwl->rwl_lk, NULL, MUTEX_DRIVER, NULL);
		cv_init(&rwl->rwl_cv, NULL, CV_DRIVER, NULL);
		rwl->rwl_owner = NULL;
		rwl->rwl_readers = 0;
		membar_producer();
		rwl->rwl_state = 2;
		return;
	}
	while (rwl->rwl_state != 2)
		SMT_PAUSE();
	membar_consumer();
}

void
orw_init_flags(struct rwlock *rwl, const char *name, int flags)
{
	rwl->rwl_name = name;
	rwl->rwl_state = 0;
	orw_ready(rwl);
}

static int
orw_take(struct rwlock *rwl, int flags)
{
	int wr = (flags & RW_OPMASK) == RW_WRITE;

	while (rwl->rwl_owner != NULL || (wr && rwl->rwl_readers > 0)) {
		if (rwl->rwl_owner == curthread)
			panic("rwlock %s: recursive lock", rwl->rwl_name);
		if (flags & RW_NOSLEEP)
			return EBUSY;
		if (flags & RW_INTR) {
			if (cv_wait_sig(&rwl->rwl_cv, &rwl->rwl_lk) == 0)
				return EINTR;
		} else
			cv_wait(&rwl->rwl_cv, &rwl->rwl_lk);
	}
	if (wr)
		rwl->rwl_owner = curthread;
	else
		rwl->rwl_readers++;
	return 0;
}

static void
orw_drop(struct rwlock *rwl)
{
	if (rwl->rwl_owner == curthread)
		rwl->rwl_owner = NULL;
	else {
		ASSERT(rwl->rwl_readers > 0);
		rwl->rwl_readers--;
	}
	cv_broadcast(&rwl->rwl_cv);
}

int
orw_enter(struct rwlock *rwl, int flags)
{
	int error;

	orw_ready(rwl);
	mutex_enter(&rwl->rwl_lk);
	error = orw_take(rwl, flags);
	mutex_exit(&rwl->rwl_lk);
	return error;
}

void
orw_exit(struct rwlock *rwl)
{
	mutex_enter(&rwl->rwl_lk);
	orw_drop(rwl);
	mutex_exit(&rwl->rwl_lk);
}

int
orw_status(struct rwlock *rwl)
{
	if (rwl->rwl_state != 2)
		return 0;
	if (rwl->rwl_owner == curthread)
		return RW_WRITE;
	if (rwl->rwl_owner != NULL)
		return RW_WRITE_OTHER;
	if (rwl->rwl_readers > 0)
		return RW_READ;
	return 0;
}

int
rwsleep_nsec(const volatile void *ident, struct rwlock *rwl, int prio,
    const char *wmesg, uint64_t nsecs)
{
	int write, error;

	mutex_enter(&rwl->rwl_lk);
	write = rwl->rwl_owner == curthread;
	orw_drop(rwl);
	error = sleep_on(ident, &rwl->rwl_lk, prio | PNORELOCK, nsecs);
	if ((prio & PNORELOCK) == 0) {
		mutex_enter(&rwl->rwl_lk);
		(void)orw_take(rwl, write ? RW_WRITE : RW_READ);
		mutex_exit(&rwl->rwl_lk);
	}
	return error;
}

/* ---- sleep queue for linux task states ---- */

#define NSLEEPERS	1024

struct sleeper {
	kthread_t	*s_thr;
	int		s_woken;
	int		s_prio;
	kcondvar_t	s_cv;
};

static struct sleeper sleepers[NSLEEPERS];
static kmutex_t sleepers_lock;
static volatile uint_t sleepers_state;

static void
sleepers_init(void)
{
	int i;

	if (__predict_true(sleepers_state == 2))
		return;
	if (atomic_cas_uint(&sleepers_state, 0, 1) == 0) {
		mutex_init(&sleepers_lock, NULL, MUTEX_DRIVER, NULL);
		for (i = 0; i < NSLEEPERS; i++)
			cv_init(&sleepers[i].s_cv, NULL, CV_DRIVER, NULL);
		membar_producer();
		sleepers_state = 2;
		return;
	}
	while (sleepers_state != 2)
		SMT_PAUSE();
	membar_consumer();
}

static struct sleeper *
sleeper_find(kthread_t *t)
{
	unsigned int h = ((uintptr_t)t >> 6) % NSLEEPERS, i;

	for (i = 0; i < NSLEEPERS; i++) {
		struct sleeper *s = &sleepers[(h + i) % NSLEEPERS];
		if (s->s_thr == t)
			return s;
	}
	return NULL;
}

static struct sleeper *
sleeper_alloc(kthread_t *t)
{
	unsigned int h = ((uintptr_t)t >> 6) % NSLEEPERS, i;

	for (i = 0; i < NSLEEPERS; i++) {
		struct sleeper *s = &sleepers[(h + i) % NSLEEPERS];
		if (s->s_thr == NULL) {
			s->s_thr = t;
			return s;
		}
	}
	panic("drm: more than %d sleeping threads", NSLEEPERS);
	return NULL;
}

void
sleep_setup(const volatile void *ident, int prio, const char *wmesg)
{
	struct sleeper *s;

	sleepers_init();
	mutex_enter(&sleepers_lock);
	if ((s = sleeper_find(curthread)) == NULL)
		s = sleeper_alloc(curthread);
	s->s_woken = 0;
	s->s_prio = prio;
	mutex_exit(&sleepers_lock);
}

int
sleep_finish(uint64_t nsecs, int do_sleep)
{
	struct sleeper *s;
	clock_t r;
	int error = 0;

	sleepers_init();
	mutex_enter(&sleepers_lock);
	s = sleeper_find(curthread);
	if (s == NULL) {
		mutex_exit(&sleepers_lock);
		return 0;
	}
	if (do_sleep && !s->s_woken) {
		if (nsecs == 0)
			error = EWOULDBLOCK;
		else if (nsecs == INFSLP) {
			if (s->s_prio & PCATCH) {
				if (cv_wait_sig(&s->s_cv, &sleepers_lock) == 0)
					error = EINTR;
			} else
				cv_wait(&s->s_cv, &sleepers_lock);
		} else {
			clock_t ticks = illumos_nsec2ticks(nsecs);

			if (s->s_prio & PCATCH)
				r = cv_reltimedwait_sig(&s->s_cv, &sleepers_lock,
				    ticks, TR_CLOCK_TICK);
			else
				r = cv_reltimedwait(&s->s_cv, &sleepers_lock,
				    ticks, TR_CLOCK_TICK);
			if (r == 0)
				error = EINTR;
			else if (r < 0)
				error = EWOULDBLOCK;
		}
	}
	s->s_thr = NULL;
	mutex_exit(&sleepers_lock);
	return error;
}

int
illumos_sleeping(kthread_t *t)
{
	int r;

	sleepers_init();
	mutex_enter(&sleepers_lock);
	r = sleeper_find(t) != NULL;
	mutex_exit(&sleepers_lock);
	return r;
}

void
illumos_unsleep(kthread_t *t)
{
	struct sleeper *s;

	sleepers_init();
	mutex_enter(&sleepers_lock);
	if ((s = sleeper_find(t)) != NULL)
		s->s_thr = NULL;
	mutex_exit(&sleepers_lock);
}

/*
 * wake t if its set up to sleep and also any msleep tsleep with t itself
 * as the ident dma_fence_default_wait sleeps like that
 */
int
wakeup_proc(kthread_t *t)
{
	struct sleeper *s;
	int r = 0;

	sleepers_init();
	mutex_enter(&sleepers_lock);
	if ((s = sleeper_find(t)) != NULL && !s->s_woken) {
		s->s_woken = 1;
		cv_broadcast(&s->s_cv);
		r = 1;
	}
	mutex_exit(&sleepers_lock);
	wakeup(t);
	return r;
}
