/* openbsd task queues on illumos kernel threads see illumos_task.c */
#ifndef _ILLUMOS_TASK_OBSD_H_
#define _ILLUMOS_TASK_OBSD_H_

struct taskq_obsd;
struct task {
	struct task	*t_next, *t_prev;
	void		(*t_func)(void *);
	void		*t_arg;
	unsigned int	t_flags;
};
#define TASK_ONQUEUE	1
#define TASKQ_MPSAFE	(1 << 0)
#define TASK_INITIALIZER(_f, _a) { NULL, NULL, (_f), (_a), 0 }

/* illumos has its own taskq_t so the openbsd struct taskq gets another name */
#define taskq		taskq_obsd
#define taskq_create	taskq_obsd_create
#define taskq_destroy	taskq_obsd_destroy
#define taskq_barrier	taskq_obsd_barrier
extern struct taskq_obsd *const systq;
extern struct taskq_obsd *const systqmp;
struct taskq_obsd *taskq_obsd_create(const char *, unsigned int, int, unsigned int);
void	taskq_obsd_destroy(struct taskq_obsd *);
void	taskq_obsd_barrier(struct taskq_obsd *);
void	task_set(struct task *, void (*)(void *), void *);
int	task_add(struct taskq_obsd *, struct task *);
int	task_del(struct taskq_obsd *, struct task *);
#define task_pending(t)	((t)->t_flags & TASK_ONQUEUE)
#endif
