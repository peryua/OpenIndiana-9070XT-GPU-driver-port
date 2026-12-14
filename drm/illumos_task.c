/*
 * openbsd task queues timeouts malloc pool and firmware loading for the
 * drm port on illumos taskq and timeout work like nbsd_task.c in the netbsd port
 */
#include <sys/types.h>
#include <sys/ksynch.h>
#include <sys/thread.h>
#include <sys/kobj.h>
#include <sys/random.h>

/* ---- task queues ---- */

struct taskq_obsd {
	kmutex_t	tq_lock;
	kcondvar_t	tq_cv;		/* new work or exit */
	kcondvar_t	tq_idle;	/* a task finished */
	struct task	*tq_head, *tq_tail;
	const char	*tq_name;
	unsigned int	tq_nthreads;
	unsigned int	tq_running;
	unsigned int	tq_alive;
	int		tq_dying;
	volatile uint_t	tq_state;	/* 0 new 1 starting 2 running */
};

static struct taskq_obsd systq_store = { .tq_name = "systq", .tq_nthreads = 1 };
static struct taskq_obsd systqmp_store = { .tq_name = "systqmp", .tq_nthreads = 1 };
struct taskq_obsd *const systq = &systq_store;
struct taskq_obsd *const systqmp = &systqmp_store;

static void
taskq_thread(void *arg)
{
	struct taskq_obsd *tq = arg;
	struct task *t;
	void (*fn)(void *);
	void *fa;

	mutex_enter(&tq->tq_lock);
	for (;;) {
		while ((t = tq->tq_head) == NULL && !tq->tq_dying)
			cv_wait(&tq->tq_cv, &tq->tq_lock);
		if (t == NULL)
			break;
		tq->tq_head = t->t_next;
		if (tq->tq_head == NULL)
			tq->tq_tail = NULL;
		t->t_next = NULL;
		t->t_flags &= ~TASK_ONQUEUE;
		fn = t->t_func;
		fa = t->t_arg;
		tq->tq_running++;
		mutex_exit(&tq->tq_lock);
		(*fn)(fa);	/* fn can free t or add it again */
		mutex_enter(&tq->tq_lock);
		tq->tq_running--;
		cv_broadcast(&tq->tq_idle);
	}
	tq->tq_alive--;
	cv_broadcast(&tq->tq_idle);
	mutex_exit(&tq->tq_lock);
	thread_exit();
}

static void
taskq_start(struct taskq_obsd *tq)
{
	unsigned int i;

	if (atomic_cas_uint(&tq->tq_state, 0, 1) != 0) {
		while (tq->tq_state != 2)
			SMT_PAUSE();
		return;
	}
	mutex_init(&tq->tq_lock, NULL, MUTEX_DRIVER, NULL);
	cv_init(&tq->tq_cv, NULL, CV_DRIVER, NULL);
	cv_init(&tq->tq_idle, NULL, CV_DRIVER, NULL);
	tq->tq_head = tq->tq_tail = NULL;
	for (i = 0; i < tq->tq_nthreads; i++) {
		(void) thread_create(NULL, 0, taskq_thread, tq, 0, &p0,
		    TS_RUN, minclsyspri);
		tq->tq_alive++;
	}
	membar_producer();
	tq->tq_state = 2;
}

struct taskq_obsd *
taskq_obsd_create(const char *name, unsigned int nthreads, int ipl,
    unsigned int flags)
{
	struct taskq_obsd *tq = kmem_zalloc(sizeof (*tq), KM_SLEEP);

	tq->tq_name = name;
	tq->tq_nthreads = nthreads ? nthreads : 1;
	taskq_start(tq);
	return tq;
}

void
taskq_obsd_destroy(struct taskq_obsd *tq)
{
	mutex_enter(&tq->tq_lock);
	tq->tq_dying = 1;
	cv_broadcast(&tq->tq_cv);
	while (tq->tq_alive > 0)
		cv_wait(&tq->tq_idle, &tq->tq_lock);
	mutex_exit(&tq->tq_lock);
	cv_destroy(&tq->tq_cv);
	cv_destroy(&tq->tq_idle);
	mutex_destroy(&tq->tq_lock);
	kmem_free(tq, sizeof (*tq));
}

/*
 * lazy fix waits for the queue to drain completely so a task that keeps
 * adding itself again can delay the barrier its fine for drm flush cancel
 */
void
taskq_obsd_barrier(struct taskq_obsd *tq)
{
	taskq_start(tq);
	mutex_enter(&tq->tq_lock);
	while (tq->tq_head != NULL || tq->tq_running > 0)
		cv_wait(&tq->tq_idle, &tq->tq_lock);
	mutex_exit(&tq->tq_lock);
}

void
task_set(struct task *t, void (*fn)(void *), void *arg)
{
	t->t_func = fn;
	t->t_arg = arg;
	t->t_flags = 0;
	t->t_next = t->t_prev = NULL;
}

int
task_add(struct taskq_obsd *tq, struct task *t)
{
	int added = 0;

	taskq_start(tq);
	mutex_enter(&tq->tq_lock);
	if (!(t->t_flags & TASK_ONQUEUE)) {
		t->t_flags |= TASK_ONQUEUE;
		t->t_next = NULL;
		t->t_prev = tq->tq_tail;
		if (tq->tq_tail)
			tq->tq_tail->t_next = t;
		else
			tq->tq_head = t;
		tq->tq_tail = t;
		cv_signal(&tq->tq_cv);
		added = 1;
	}
	mutex_exit(&tq->tq_lock);
	return added;
}

int
task_del(struct taskq_obsd *tq, struct task *t)
{
	int removed = 0;

	if (!(t->t_flags & TASK_ONQUEUE))
		return 0;
	mutex_enter(&tq->tq_lock);
	if (t->t_flags & TASK_ONQUEUE) {
		if (t->t_prev)
			t->t_prev->t_next = t->t_next;
		else
			tq->tq_head = t->t_next;
		if (t->t_next)
			t->t_next->t_prev = t->t_prev;
		else
			tq->tq_tail = t->t_prev;
		t->t_next = t->t_prev = NULL;
		t->t_flags &= ~TASK_ONQUEUE;
		removed = 1;
	}
	mutex_exit(&tq->tq_lock);
	return removed;
}

/* ---- timeouts ---- */

static void
timeout_fire(void *arg)
{
	struct timeout *to = arg;

	mutex_enter(&to->to_lock);
	to->to_pending = 0;
	to->to_id = 0;
	mutex_exit(&to->to_lock);
	(*to->to_func)(to->to_arg);
}

void
timeout_set(struct timeout *to, void (*fn)(void *), void *arg)
{
	if (!to->to_init)
		mutex_init(&to->to_lock, NULL, MUTEX_DRIVER, NULL);
	to->to_func = fn;
	to->to_arg = arg;
	to->to_id = 0;
	to->to_pending = 0;
	to->to_init = 1;
}

/* returns 1 if the timeout wasnt pending already like openbsd */
int
timeout_add(struct timeout *to, int ticks)
{
	timeout_id_t old;
	int was;

	if (ticks <= 0)
		ticks = 1;
	mutex_enter(&to->to_lock);
	was = to->to_pending;
	old = to->to_id;
	to->to_id = 0;
	mutex_exit(&to->to_lock);
	if (old != 0)
		(void) untimeout(old);
	mutex_enter(&to->to_lock);
	to->to_pending = 1;
	to->to_time = getticks() + ticks;
	to->to_id = timeout(timeout_fire, to, ticks);
	mutex_exit(&to->to_lock);
	return !was;
}

int
timeout_add_nsec(struct timeout *to, uint64_t ns)
{
	uint64_t t = drv_usectohz(ns / 1000) + 1;

	return timeout_add(to, t > INT_MAX ? INT_MAX : (int)t);
}

int
timeout_del(struct timeout *to)
{
	timeout_id_t id;
	int was;

	if (!to->to_init)
		return 0;
	mutex_enter(&to->to_lock);
	was = to->to_pending;
	id = to->to_id;
	to->to_id = 0;
	to->to_pending = 0;
	mutex_exit(&to->to_lock);
	if (id != 0)
		(void) untimeout(id);	/* also waits for a running handler */
	return was;
}

int
timeout_del_barrier(struct timeout *to)
{
	return timeout_del(to);
}

/* ---- malloc with a size header cuz openbsd free often gets size 0 ---- */

#define MHDR	16

void *
illumos_malloc(size_t size, int flags)
{
	size_t *p;

	p = (flags & M_ZERO) ?
	    kmem_zalloc(size + MHDR, (flags & M_NOWAIT) ? KM_NOSLEEP : KM_SLEEP) :
	    kmem_alloc(size + MHDR, (flags & M_NOWAIT) ? KM_NOSLEEP : KM_SLEEP);
	if (p == NULL)
		return NULL;
	*p = size;
	return (char *)p + MHDR;
}

void
illumos_free(void *addr)
{
	size_t *p = (size_t *)((char *)addr - MHDR);

	kmem_free(p, *p + MHDR);
}

/* ---- pool on kmem caches ---- */

void
obsd_pool_init(struct pool *pp, size_t size, unsigned int align,
    unsigned int ioff, int flags, const char *wchan, void *palloc, int ipl)
{
	pp->pr_size = size;
	pp->pr_cache = kmem_cache_create((char *)wchan, size,
	    align ? align : 8, NULL, NULL, NULL, NULL, NULL, 0);
}

void
obsd_pool_destroy(struct pool *pp)
{
	kmem_cache_destroy(pp->pr_cache);
}

void *
obsd_pool_get(struct pool *pp, int flags)
{
	void *p = kmem_cache_alloc(pp->pr_cache,
	    (flags & PR_NOWAIT) ? KM_NOSLEEP : KM_SLEEP);

	if (p != NULL && (flags & PR_ZERO))
		bzero(p, pp->pr_size);
	return p;
}

void
obsd_pool_put(struct pool *pp, void *p)
{
	kmem_cache_free(pp->pr_cache, p);
}

/* ---- random ---- */

void
arc4random_buf(void *buf, size_t len)
{
	(void) random_get_pseudo_bytes(buf, len);
}

/* ---- uvm object bookkeeping the mappings are in illumos_devmap.c ---- */

void
uvm_obj_init(struct uvm_object *uobj, const struct uvm_pagerops *ops,
    bool alock, int refs)
{
	uobj->pgops = ops;
	uobj->uo_refs = refs;
	uobj->uo_maps = NULL;
	uobj->vmobjlock = kmem_alloc(sizeof (kmutex_t), KM_SLEEP);
	mutex_init(uobj->vmobjlock, NULL, MUTEX_DRIVER, NULL);
}

void
uvm_obj_destroy(struct uvm_object *uobj, bool dlock)
{
	if (uobj->vmobjlock != NULL) {
		mutex_destroy(uobj->vmobjlock);
		kmem_free(uobj->vmobjlock, sizeof (kmutex_t));
		uobj->vmobjlock = NULL;
	}
}

/* lazy fix no anonymous swap objects ttm swap out to disk doesnt work */
struct uvm_object *
uao_create(vsize_t size, int flags)
{
	return NULL;
}

void
uao_detach(struct uvm_object *uobj)
{
}

/* ---- firmware from /lib/firmware/<name> read with the kernel file reader ---- */

int loadfirmware(const char *, u_char **, size_t *);

int
loadfirmware(const char *name, u_char **bufp, size_t *buflen)
{
	char path[MAXPATHLEN];
	struct _buf *f;
	uint64_t size;
	u_char *buf;
	int n;

	if (snprintf(path, sizeof (path), "/lib/firmware/%s", name) >=
	    (int)sizeof (path))
		return EINVAL;
	if ((f = kobj_open_file(path)) == (struct _buf *)-1)
		return ENOENT;
	if (kobj_get_filesize(f, &size) != 0 || size == 0 ||
	    size > 64ULL * 1024 * 1024) {	/* biggest amdgpu blob is like 5 MB */
		kobj_close_file(f);
		return EFBIG;
	}
	buf = illumos_malloc(size, M_WAITOK);
	n = kobj_read_file(f, (char *)buf, size, 0);
	kobj_close_file(f);
	if (n != (int)size) {
		illumos_free(buf);
		return EIO;
	}
	*bufp = buf;
	*buflen = size;
	return 0;
}

/*
 * size of the firmware framebuffer at the start of vram keep it out of vram
 * allocations lazy fix 1920x1080x4 rounded up read fb_info for bigger
 * modes once the console hand over exists
 */
psize_t efifb_stolen(void);

psize_t
efifb_stolen(void)
{
	return 8 * 1024 * 1024;
}
