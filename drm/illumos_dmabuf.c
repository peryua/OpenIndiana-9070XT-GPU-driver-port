/*
 * dma-buf file descriptors on illumos every exported dma_buf gets a minor
 * of our driver DMABUF_MINOR_BASE + slot the fd is a spec vnode of that
 * minor opened and installed with falloc and setf the fd owns the
 * reference dma_buf_fd got like on linux the last close of the
 * minor drops it dma_buf_get goes from an fd back to the object
 */
#include <sys/types.h>
#include <sys/file.h>
#include <sys/vnode.h>
#include <sys/cred.h>
#include <sys/sunddi.h>

#include <linux/dma-buf.h>

extern int falloc(struct vnode *, int, file_t **, int *);
extern void setf(int, file_t *);
extern file_t *getf(int);
extern void releasef(int);
extern struct vnode *makespecvp(dev_t, vtype_t);
extern dev_info_t *illumos_amdgpu_dip;

#define DMABUF_MINOR_BASE	4096
#define DMABUF_MAX		4096

static struct dma_buf *dmabufs[DMABUF_MAX];
static kmutex_t dmabuf_lock;
static volatile uint_t dmabuf_state;

static void
dmabuf_init(void)
{
	if (__predict_true(dmabuf_state == 2))
		return;
	if (atomic_cas_uint(&dmabuf_state, 0, 1) == 0) {
		mutex_init(&dmabuf_lock, NULL, MUTEX_DRIVER, NULL);
		membar_producer();
		dmabuf_state = 2;
		return;
	}
	while (dmabuf_state != 2)
		SMT_PAUSE();
}

int
illumos_is_dmabuf_minor(minor_t m)
{
	return m >= DMABUF_MINOR_BASE && m < DMABUF_MINOR_BASE + DMABUF_MAX;
}

/* last close of a dma-buf minor the fd reference goes away */
void
illumos_dmabuf_close(minor_t m)
{
	struct dma_buf *db;

	dmabuf_init();
	mutex_enter(&dmabuf_lock);
	db = dmabufs[m - DMABUF_MINOR_BASE];
	dmabufs[m - DMABUF_MINOR_BASE] = NULL;
	mutex_exit(&dmabuf_lock);
	if (db != NULL)
		dma_buf_put(db);
}

int
dma_buf_fd(struct dma_buf *dmabuf, int flags)
{
	struct vnode *vp;
	file_t *fp;
	int slot, fd, error;

	dmabuf_init();
	if (illumos_amdgpu_dip == NULL)
		return -ENXIO;
	mutex_enter(&dmabuf_lock);
	for (slot = 0; slot < DMABUF_MAX; slot++)
		if (dmabufs[slot] == NULL)
			break;
	if (slot == DMABUF_MAX) {
		mutex_exit(&dmabuf_lock);
		return -EMFILE;
	}
	dmabufs[slot] = dmabuf;
	mutex_exit(&dmabuf_lock);

	vp = makespecvp(makedevice(ddi_driver_major(illumos_amdgpu_dip),
	    DMABUF_MINOR_BASE + slot), VCHR);
	if ((error = VOP_OPEN(&vp, FREAD | FWRITE, CRED(), NULL)) != 0) {
		VN_RELE(vp);
		goto fail;
	}
	if ((error = falloc(vp, FREAD | FWRITE, &fp, &fd)) != 0) {
		(void) VOP_CLOSE(vp, FREAD | FWRITE, 1, (offset_t)0, CRED(),
		    NULL);
		VN_RELE(vp);
		goto fail;
	}
	setf(fd, fp);
	mutex_exit(&fp->f_tlock);
	/* lazy fix O_CLOEXEC doesnt get applied libdrm only asks for it */
	return fd;
fail:
	mutex_enter(&dmabuf_lock);
	dmabufs[slot] = NULL;
	mutex_exit(&dmabuf_lock);
	return -error;
}

struct dma_buf *
dma_buf_get(int fd)
{
	struct dma_buf *db = NULL;
	struct vnode *vp;
	file_t *fp;
	minor_t m;

	dmabuf_init();
	if ((fp = getf(fd)) == NULL)
		return ERR_PTR(-EBADF);
	vp = fp->f_vnode;
	if (vp != NULL && vp->v_type == VCHR && illumos_amdgpu_dip != NULL &&
	    getmajor(vp->v_rdev) == ddi_driver_major(illumos_amdgpu_dip) &&
	    illumos_is_dmabuf_minor(m = getminor(vp->v_rdev))) {
		mutex_enter(&dmabuf_lock);
		db = dmabufs[m - DMABUF_MINOR_BASE];
		if (db != NULL)
			get_dma_buf(db);
		mutex_exit(&dmabuf_lock);
	}
	releasef(fd);
	return db ? db : ERR_PTR(-EINVAL);
}
