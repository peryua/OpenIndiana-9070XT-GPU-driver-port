/*
 * user mappings of gem ttm buffers on illumos through devmap instead of the
 * bsd uvm pager fault path
 *
 * - vram aka iomem buffers devmap_devmem_setup on the bar that has them
 * - system memory buffers their pages get mapped contiguous in the kernel
 *   with vmap and exported with a gfx_private umem cookie
 * - when ttm moves or evicts a buffer illumos_gem_unmap unloads every user
 *   mapping of it the next access comes through illumos_map_access which
 *   looks the buffer up again and remaps
 */
#include <sys/types.h>
#include <sys/ddi.h>
#include <sys/sunddi.h>
#include <sys/ddidevmap.h>
#include <sys/gfx_private.h>

#include <drm/drm_device.h>
#include <drm/drm_gem.h>
#include <drm/ttm/ttm_bo.h>
#include <drm/ttm/ttm_tt.h>
#include <drm/ttm/ttm_caching.h>

int	ttm_bo_illumos_backing(struct ttm_buffer_object *,
	    vm_fault_t (*)(struct ttm_buffer_object *), int *, paddr_t *, int *);
void	ttm_bo_illumos_done(struct ttm_buffer_object *);
vm_fault_t amdgpu_bo_fault_reserve_notify(struct ttm_buffer_object *);

/* bar index aka reg entry and physical base of the gpu vram aperture */
extern int illumos_vram_rnumber;
extern paddr_t illumos_vram_base;

struct illumos_map {
	struct illumos_map	*next;		/* on the objects list */
	struct illumos_map	*anext;		/* on allmaps */
	devmap_cookie_t		dhp;
	struct uvm_object	*uobj;
	offset_t		off;	/* device offset where the mapping starts */
	size_t			len;
	int			valid;
	/* system memory backing thats exported rn */
	void			*kva;
	size_t			kvalen;
	ddi_umem_cookie_t	cookie;
};

static kmutex_t maps_lock;
static struct illumos_map *allmaps;	/* to find a record by devmap handle */
static volatile uint_t maps_state;

static void
maps_init(void)
{
	if (__predict_true(maps_state == 2))
		return;
	if (atomic_cas_uint(&maps_state, 0, 1) == 0) {
		mutex_init(&maps_lock, NULL, MUTEX_DRIVER, NULL);
		membar_producer();
		maps_state = 2;
		return;
	}
	while (maps_state != 2)
		SMT_PAUSE();
}

static ddi_device_acc_attr_t acc_wc = {
	DDI_DEVICE_ATTR_V0, DDI_NEVERSWAP_ACC, DDI_MERGING_OK_ACC
};
static ddi_device_acc_attr_t acc_uc = {
	DDI_DEVICE_ATTR_V0, DDI_NEVERSWAP_ACC, DDI_STRICTORDER_ACC
};
static ddi_device_acc_attr_t acc_cached = {
	DDI_DEVICE_ATTR_V0, DDI_NEVERSWAP_ACC, DDI_STORECACHING_OK_ACC
};

static ddi_device_acc_attr_t *
acc_for(int caching)
{
	switch (caching) {
	case ttm_write_combined:
		return &acc_wc;
	case ttm_uncached:
		return &acc_uc;
	default:
		return &acc_cached;
	}
}

static pgprot_t
prot_for(int caching)
{
	switch (caching) {
	case ttm_write_combined:
		return PMAP_WRITE_COMBINE;
	case ttm_uncached:
		return PMAP_NOCACHE;
	default:
		return 0;
	}
}

static void
drop_kva(struct illumos_map *m)
{
	if (m->cookie != NULL) {
		gfxp_umem_cookie_destroy(m->cookie);
		m->cookie = NULL;
	}
	if (m->kva != NULL) {
		vunmap(m->kva, m->kvalen);
		m->kva = NULL;
	}
}

static struct devmap_callback_ctl illumos_map_ops;

/*
 * point the mapping at where the buffer is rn setup is 1 from the
 * devmap entry and 0 from the access callback when it remaps
 */
static int
map_backing(struct illumos_map *m, dev_info_t *dip, int setup)
{
	struct drm_gem_object *obj =
	    container_of(m->uobj, struct drm_gem_object, uobj);
	/* lazy fix every gem object of this driver is an amdgpu ttm bo */
	struct ttm_buffer_object *bo =
	    container_of(obj, struct ttm_buffer_object, base);
	uint_t maxprot = PROT_READ | PROT_WRITE | PROT_USER;
	paddr_t paddr;
	int iomem, caching, err;
	offset_t boff;

	err = ttm_bo_illumos_backing(bo, amdgpu_bo_fault_reserve_notify,
	    &iomem, &paddr, &caching);
	if (err)
		return err;
	/* offset of the mapping inside the bo the vma node starts at 0 */
	boff = m->off - ((offset_t)drm_vma_node_start(&obj->vma_node) << PAGE_SHIFT);
	if (boff < 0 || boff + m->len > obj->size) {
		ttm_bo_illumos_done(bo);
		return EINVAL;
	}
	drop_kva(m);

	if (iomem) {
		offset_t roff = paddr - illumos_vram_base + boff;

		err = setup ?
		    devmap_devmem_setup(m->dhp, dip, &illumos_map_ops,
		    illumos_vram_rnumber, roff, m->len, maxprot,
		    IOMEM_DATA_UC_WR_COMBINE, acc_for(caching)) :
		    devmap_devmem_remap(m->dhp, dip, illumos_vram_rnumber, roff,
		    m->len, maxprot, IOMEM_DATA_UC_WR_COMBINE, acc_for(caching));
	} else {
		unsigned int first = boff >> PAGE_SHIFT;
		unsigned int n = m->len >> PAGE_SHIFT;

		m->kva = vmap(&bo->ttm->pages[first], n, 0, prot_for(caching));
		m->kvalen = m->len;
		m->cookie = m->kva ? gfxp_umem_cookie_init(m->kva, m->len) : NULL;
		if (m->cookie == NULL)
			err = ENOMEM;
		else
			err = setup ?
			    gfxp_devmap_umem_setup(m->dhp, dip, &illumos_map_ops,
			    m->cookie, 0, m->len, maxprot, 0, acc_for(caching)) :
			    devmap_umem_remap(m->dhp, dip, m->cookie, 0, m->len,
			    maxprot, 0, acc_for(caching));
	}
	if (err == 0)
		m->valid = 1;
	ttm_bo_illumos_done(bo);
	return err;
}

int
illumos_gem_devmap(struct drm_device *dev, struct uvm_object *uobj,
    devmap_cookie_t dhp, offset_t off, size_t len)
{
	struct device *self = dev->dev;
	struct illumos_map *m;
	int err;

	maps_init();
	m = kmem_zalloc(sizeof (*m), KM_SLEEP);
	m->dhp = dhp;
	m->uobj = uobj;		/* holds the gem reference from the lookup */
	m->off = off;
	m->len = len;
	err = map_backing(m, self->dv_dip, 1);
	if (err) {
		drop_kva(m);
		kmem_free(m, sizeof (*m));
		uobj->pgops->pgo_detach(uobj);
		return err;
	}
	mutex_enter(&maps_lock);
	m->next = uobj->uo_maps;
	uobj->uo_maps = m;
	m->anext = allmaps;
	allmaps = m;
	mutex_exit(&maps_lock);
	return 0;
}

/* ttm moved or evicted the buffer so make every user mapping fault again */
void
illumos_gem_unmap(struct uvm_object *uobj)
{
	struct illumos_map *m;

	maps_init();
	mutex_enter(&maps_lock);
	for (m = uobj->uo_maps; m != NULL; m = m->next) {
		if (m->valid) {
			m->valid = 0;
			(void) devmap_unload(m->dhp, m->off, m->len);
		}
	}
	mutex_exit(&maps_lock);
}

/* devmap calls this after our devmap entry attach the record to the handle */
static int
illumos_map_map(devmap_cookie_t dhp, dev_t dev, uint_t flags, offset_t off,
    size_t len, void **pvtp)
{
	struct illumos_map *m;

	mutex_enter(&maps_lock);
	for (m = allmaps; m != NULL; m = m->anext)
		if (m->dhp == dhp)
			break;
	mutex_exit(&maps_lock);
	*pvtp = m;
	return 0;
}

static int
illumos_map_access(devmap_cookie_t dhp, void *pvtp, offset_t off, size_t len,
    uint_t type, uint_t rw)
{
	struct illumos_map *m = pvtp;
	dev_info_t *dip;
	int err;

	if (m == NULL)
		return devmap_default_access(dhp, pvtp, off, len, type, rw);
	if (!m->valid) {
		extern dev_info_t *illumos_amdgpu_dip;

		dip = illumos_amdgpu_dip;
		while ((err = map_backing(m, dip, 0)) == EAGAIN)
			delay(1);
		if (err)
			return err;
	}
	return devmap_load(dhp, off, len, type, rw);
}

static int
illumos_map_dup(devmap_cookie_t dhp, void *pvtp, devmap_cookie_t new_dhp,
    void **new_pvtp)
{
	*new_pvtp = NULL;	/* lazy fix a forked child keeps the pages it has */
	return 0;
}

static void
illumos_map_unmap(devmap_cookie_t dhp, void *pvtp, offset_t off, size_t len,
    devmap_cookie_t new_dhp1, void **new_pvtp1, devmap_cookie_t new_dhp2,
    void **new_pvtp2)
{
	struct illumos_map *m = pvtp, **pp;

	if (m == NULL)
		return;
	mutex_enter(&maps_lock);
	for (pp = (struct illumos_map **)&m->uobj->uo_maps; *pp != NULL;
	    pp = &(*pp)->next) {
		if (*pp == m) {
			*pp = m->next;
			break;
		}
	}
	for (pp = &allmaps; *pp != NULL; pp = &(*pp)->anext) {
		if (*pp == m) {
			*pp = m->anext;
			break;
		}
	}
	mutex_exit(&maps_lock);
	drop_kva(m);
	m->uobj->pgops->pgo_detach(m->uobj);
	kmem_free(m, sizeof (*m));
	if (new_pvtp1)
		*new_pvtp1 = NULL;
	if (new_pvtp2)
		*new_pvtp2 = NULL;
}

static struct devmap_callback_ctl illumos_map_ops = {
	.devmap_rev = DEVMAP_OPS_REV,
	.devmap_map = illumos_map_map,
	.devmap_access = illumos_map_access,
	.devmap_dup = illumos_map_dup,
	.devmap_unmap = illumos_map_unmap,
};
