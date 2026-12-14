/* openbsd timeout on illumos timeout and untimeout see illumos_task.c */
#ifndef _ILLUMOS_TIMEOUT_OBSD_H_
#define _ILLUMOS_TIMEOUT_OBSD_H_
struct timeout {
	timeout_id_t	to_id;
	void		(*to_func)(void *);
	void		*to_arg;
	kmutex_t	to_lock;
	int		to_init;
	int		to_pending;
	int		to_time;
};
void	timeout_set(struct timeout *, void (*)(void *), void *);
int	timeout_add(struct timeout *, int);
int	timeout_add_nsec(struct timeout *, uint64_t);
int	timeout_del(struct timeout *);
int	timeout_del_barrier(struct timeout *);
#define timeout_add_usec(to, us)	timeout_add_nsec(to, (uint64_t)(us) * 1000)
#define timeout_add_msec(to, ms)	timeout_add_nsec(to, (uint64_t)(ms) * 1000000)
#define timeout_add_sec(to, s)		timeout_add_nsec(to, (uint64_t)(s) * 1000000000)
#define timeout_initialized(to)		((to)->to_init)
#define timeout_pending(to)		((to)->to_init && (to)->to_pending)
#endif
