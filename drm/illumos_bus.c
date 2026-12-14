/*
 * bus_space bus_dma and vm_page for the drm port on illumos
 * - bus_space physical ranges aka pci bars mapped with gfx_private
 *   gfxp_map_kernel_space write combined when its asked to be prefetchable
 * - bus_dma ddi_dma_* handles memory from ddi_dma_mem_alloc keeps its
 *   kernel address in the segment so ttm pages dont need an extra mapping
 * - vm_page every page we hand out gets registered by physical address for
 *   PHYS_TO_VM_PAGE
 */
#include <sys/types.h>
#include <sys/ddi.h>
#include <sys/sunddi.h>
#include <sys/kmem.h>
#include <vm/hat.h>
#include <vm/as.h>
#include <vm/seg_kmem.h>
#include <dev/pci/pcivar.h>

/* gfx_private aka misc/gfx_private */
#define GFXP_MEMORY_CACHED		0
#define GFXP_MEMORY_UNCACHED		1
#define GFXP_MEMORY_WRITECOMBINED	2
extern caddr_t gfxp_map_kernel_space(uint64_t, size_t, uint32_t);
extern void gfxp_unmap_kernel_space(caddr_t, size_t);

/* ---- bus_space ---- */

int
bus_space_map(bus_space_tag_t t, bus_addr_t addr, bus_size_t size, int flags,
    bus_space_handle_t *hp)
{
	uint32_t mode = GFXP_MEMORY_UNCACHED;
	caddr_t va;

	if (flags & BUS_SPACE_MAP_PREFETCHABLE)
		mode = GFXP_MEMORY_WRITECOMBINED;
	else if (flags & BUS_SPACE_MAP_CACHEABLE)
		mode = GFXP_MEMORY_CACHED;
	va = gfxp_map_kernel_space(addr, size, mode);
	if (va == NULL)
		return ENOMEM;
	*hp = (bus_space_handle_t)va;
	return 0;
}

void
bus_space_unmap(bus_space_tag_t t, bus_space_handle_t h, bus_size_t size)
{
	gfxp_unmap_kernel_space((caddr_t)h, size);
}

/* ---- vm_page registry ---- */

#define PGHASH	4096
static struct vm_page *pghash[PGHASH];
static kmutex_t pghash_lock;
static volatile uint_t pghash_state;

static void
pghash_init(void)
{
	if (__predict_true(pghash_state == 2))
		return;
	if (atomic_cas_uint(&pghash_state, 0, 1) == 0) {
		mutex_init(&pghash_lock, NULL, MUTEX_DRIVER, NULL);
		membar_producer();
		pghash_state = 2;
		return;
	}
	while (pghash_state != 2)
		SMT_PAUSE();
}

#define PGH(pa)	((unsigned)(((pa) >> PAGE_SHIFT) % PGHASH))

static void
pg_register(struct vm_page *pg, int n)
{
	int i;

	pghash_init();
	mutex_enter(&pghash_lock);
	for (i = 0; i < n; i++) {
		unsigned h = PGH(pg[i].phys_addr);

		pg[i].hnext = pghash[h];
		pghash[h] = &pg[i];
	}
	mutex_exit(&pghash_lock);
}

static void
pg_unregister(struct vm_page *pg, int n)
{
	struct vm_page **pp;
	int i;

	mutex_enter(&pghash_lock);
	for (i = 0; i < n; i++) {
		for (pp = &pghash[PGH(pg[i].phys_addr)]; *pp != NULL;
		    pp = &(*pp)->hnext) {
			if (*pp == &pg[i]) {
				*pp = pg[i].hnext;
				break;
			}
		}
	}
	mutex_exit(&pghash_lock);
}

struct vm_page *
PHYS_TO_VM_PAGE(paddr_t pa)
{
	struct vm_page *pg;

	pghash_init();
	pa &= ~(paddr_t)PAGE_MASK;
	mutex_enter(&pghash_lock);
	for (pg = pghash[PGH(pa)]; pg != NULL; pg = pg->hnext)
		if (pg->phys_addr == pa)
			break;
	mutex_exit(&pghash_lock);
	return pg;
}

void *
illumos_page_kva(struct vm_page *pg)
{
	return pg->kva;
}

struct vm_page *
uvm_atopg(vaddr_t va)
{
	pfn_t pfn = hat_getpfnum(kas.a_hat, (caddr_t)va);

	if (pfn == PFN_INVALID)
		return NULL;
	return PHYS_TO_VM_PAGE(ptoa(pfn) + (va & PAGE_MASK));
}

/* ---- bus_dma ---- */

static ddi_dma_attr_t
dma_attr(bus_dma_tag_t tag, int nsegs, bus_size_t maxseg, bus_size_t align,
    bus_size_t boundary)
{
	ddi_dma_attr_t a = {
		.dma_attr_version = DMA_ATTR_V0,
		.dma_attr_addr_lo = 0,
		.dma_attr_addr_hi = tag->dma64 ? 0xffffffffffffULL : 0xffffffffULL,
		.dma_attr_count_max = 0xffffffffffffULL,
		.dma_attr_align = align ? align : PAGE_SIZE,
		.dma_attr_burstsizes = 0xfff,
		.dma_attr_minxfer = 1,
		.dma_attr_maxxfer = 0xffffffffffffULL,
		.dma_attr_seg = boundary ? boundary - 1 : 0xffffffffffffULL,
		.dma_attr_sgllen = nsegs,
		.dma_attr_granular = 1,
		.dma_attr_flags = 0,
	};
	(void)maxseg;
	return a;
}

int
bus_dmamap_create(bus_dma_tag_t tag, bus_size_t size, int nsegs,
    bus_size_t maxsegsz, bus_size_t boundary, int flags, bus_dmamap_t *mapp)
{
	ddi_dma_attr_t a = dma_attr(tag, nsegs, maxsegsz, PAGE_SIZE, boundary);
	bus_dmamap_t map;
	size_t sz = sizeof (*map) + (nsegs - 1) * sizeof (bus_dma_segment_t);

	map = kmem_zalloc(sz, (flags & BUS_DMA_NOWAIT) ? KM_NOSLEEP : KM_SLEEP);
	if (map == NULL)
		return ENOMEM;
	map->nsegs_max = nsegs;
	if (ddi_dma_alloc_handle(tag->dip, &a,
	    (flags & BUS_DMA_NOWAIT) ? DDI_DMA_DONTWAIT : DDI_DMA_SLEEP, NULL,
	    &map->dmah) != DDI_SUCCESS) {
		kmem_free(map, sz);
		return ENOMEM;
	}
	*mapp = map;
	return 0;
}

void
bus_dmamap_destroy(bus_dma_tag_t tag, bus_dmamap_t map)
{
	if (map->bound)
		bus_dmamap_unload(tag, map);
	ddi_dma_free_handle(&map->dmah);
	kmem_free(map, sizeof (*map) +
	    (map->nsegs_max - 1) * sizeof (bus_dma_segment_t));
}

int
bus_dmamap_load(bus_dma_tag_t tag, bus_dmamap_t map, void *buf,
    bus_size_t size, void *p, int flags)
{
	ddi_dma_cookie_t c;
	uint_t n, i;

	if (ddi_dma_addr_bind_handle(map->dmah, NULL, buf, size,
	    DDI_DMA_RDWR | DDI_DMA_CONSISTENT,
	    (flags & BUS_DMA_NOWAIT) ? DDI_DMA_DONTWAIT : DDI_DMA_SLEEP, NULL,
	    &c, &n) != DDI_DMA_MAPPED)
		return ENOMEM;
	if (n > (uint_t)map->nsegs_max) {
		(void) ddi_dma_unbind_handle(map->dmah);
		return EFBIG;
	}
	for (i = 0; i < n; i++) {
		if (i > 0)
			ddi_dma_nextcookie(map->dmah, &c);
		map->dm_segs[i].ds_addr = c.dmac_laddress;
		map->dm_segs[i].ds_len = c.dmac_size;
	}
	map->dm_nsegs = n;
	map->dm_mapsize = size;
	map->bound = 1;
	return 0;
}

/* memory from bus_dmamem_alloc already has bus addresses no iommu */
int
bus_dmamap_load_raw(bus_dma_tag_t tag, bus_dmamap_t map,
    bus_dma_segment_t *segs, int nsegs, bus_size_t size, int flags)
{
	int i;

	if (nsegs > map->nsegs_max)
		return EFBIG;
	for (i = 0; i < nsegs; i++) {
		map->dm_segs[i].ds_addr = segs[i].ds_addr;
		map->dm_segs[i].ds_len = segs[i].ds_len;
	}
	map->dm_nsegs = nsegs;
	map->dm_mapsize = size;
	return 0;
}

void
bus_dmamap_unload(bus_dma_tag_t tag, bus_dmamap_t map)
{
	if (map->bound) {
		(void) ddi_dma_unbind_handle(map->dmah);
		map->bound = 0;
	}
	map->dm_nsegs = 0;
	map->dm_mapsize = 0;
}

static ddi_device_acc_attr_t dmamem_acc = {
	.devacc_attr_version = DDI_DEVICE_ATTR_V0,
	.devacc_attr_endian_flags = DDI_NEVERSWAP_ACC,
	.devacc_attr_dataorder = DDI_STRICTORDER_ACC,
};

/*
 * one physically contiguous zeroed chunk per call nsegs is always 1 in
 * drm and ttm its pages get registered as struct vm_page
 */
int
bus_dmamem_alloc(bus_dma_tag_t tag, bus_size_t size, bus_size_t align,
    bus_size_t boundary, bus_dma_segment_t *segs, int nsegs, int *rsegs,
    int flags)
{
	ddi_dma_attr_t a = dma_attr(tag, 1, size, align, boundary);
	int (*sleep)(caddr_t) = (flags & BUS_DMA_NOWAIT) ? DDI_DMA_DONTWAIT : DDI_DMA_SLEEP;
	ddi_dma_cookie_t c;
	struct vm_page *pg;
	caddr_t kva;
	size_t real;
	uint_t n;
	int i, np;

	if (ddi_dma_alloc_handle(tag->dip, &a, sleep, NULL,
	    &segs[0]._ds_dmah) != DDI_SUCCESS)
		return ENOMEM;
	if (ddi_dma_mem_alloc(segs[0]._ds_dmah, size, &dmamem_acc,
	    DDI_DMA_CONSISTENT, sleep, NULL, &kva, &real,
	    &segs[0]._ds_acch) != DDI_SUCCESS)
		goto fail_handle;
	if (ddi_dma_addr_bind_handle(segs[0]._ds_dmah, NULL, kva, real,
	    DDI_DMA_RDWR | DDI_DMA_CONSISTENT, sleep, NULL, &c, &n) !=
	    DDI_DMA_MAPPED || n != 1)
		goto fail_mem;
	bzero(kva, real);	/* never give old memory to the gpu or a user */

	np = howmany(size, PAGE_SIZE);
	pg = kmem_zalloc(np * sizeof (*pg), KM_SLEEP);
	for (i = 0; i < np; i++) {
		pg[i].phys_addr = c.dmac_laddress + (paddr_t)i * PAGE_SIZE;
		pg[i].kva = kva + (size_t)i * PAGE_SIZE;
	}
	pg_register(pg, np);

	segs[0].ds_addr = c.dmac_laddress;
	segs[0].ds_len = size;
	segs[0]._ds_kva = kva;
	segs[0]._ds_reallen = real;
	*rsegs = 1;
	return 0;

fail_mem:
	ddi_dma_mem_free(&segs[0]._ds_acch);
fail_handle:
	ddi_dma_free_handle(&segs[0]._ds_dmah);
	return ENOMEM;
}

void
bus_dmamem_free(bus_dma_tag_t tag, bus_dma_segment_t *segs, int nsegs)
{
	struct vm_page *pg = PHYS_TO_VM_PAGE(segs[0].ds_addr);
	int np = howmany(segs[0].ds_len, PAGE_SIZE);

	if (pg != NULL) {
		pg_unregister(pg, np);
		kmem_free(pg, np * sizeof (*pg));
	}
	(void) ddi_dma_unbind_handle(segs[0]._ds_dmah);
	ddi_dma_mem_free(&segs[0]._ds_acch);
	ddi_dma_free_handle(&segs[0]._ds_dmah);
}

int
bus_dmamem_map(bus_dma_tag_t tag, bus_dma_segment_t *segs, int nsegs,
    size_t size, caddr_t *kvap, int flags)
{
	*kvap = segs[0]._ds_kva;
	return 0;
}

/* ---- pci bar info aka openbsd pci_mapreg_* ---- */

pcireg_t
pci_mapreg_type(pci_chipset_tag_t pc, pcitag_t tag, int reg)
{
	pcireg_t v = pci_conf_read(pc, tag, reg);

	return (v & PCI_MAPREG_TYPE_IO) ? PCI_MAPREG_TYPE_IO :
	    (v & PCI_MAPREG_MEM_TYPE_MASK);
}

/*
 * never size a bar by writing all ones to it that would stop the gpu decoding
 * its vram window and the console is in there base and size come from the
 * firmware assigned-addresses property instead the gpu is our only device
 */
extern dev_info_t *illumos_amdgpu_dip;
extern int amdgpu_bar(dev_info_t *, int, uint64_t *, uint64_t *);

int
pci_mapreg_info(pci_chipset_tag_t pc, pcitag_t tag, int reg, pcireg_t type,
    bus_addr_t *basep, bus_size_t *sizep, int *flagsp)
{
	pcireg_t lo, hi = 0;
	uint64_t b, sz;

	if (illumos_amdgpu_dip != NULL && amdgpu_bar(illumos_amdgpu_dip, reg, &b, &sz)) {
		if (basep)
			*basep = b;
		if (sizep)
			*sizep = sz;
		if (flagsp)
			*flagsp = 0;
		return 0;
	}
	lo = pci_conf_read(pc, tag, reg);
	if ((type & PCI_MAPREG_MEM_TYPE_MASK) == PCI_MAPREG_MEM_TYPE_64BIT)
		hi = pci_conf_read(pc, tag, reg + 4);
	if (basep)
		*basep = ((uint64_t)hi << 32) | (lo & ~0xfU);
	if (sizep)
		*sizep = 0;
	if (flagsp)
		*flagsp = 0;
	return 0;
}

/* ---- acpi tables amdgpu reads apu video bioses from VFCT ---- */
#include <linux/acpi.h>

extern int AcpiGetTable(char *, uint32_t, struct acpi_table_header **);
extern void AcpiPutTable(struct acpi_table_header *);

acpi_status
acpi_get_table(const char *sig, int instance, struct acpi_table_header **hdr)
{
	char s[5];

	(void) strlcpy(s, sig, sizeof (s));
	return (AcpiGetTable(s, instance, hdr) == 0 ? 0 : AE_NOT_FOUND);
}

void
acpi_put_table(struct acpi_table_header *hdr)
{
	AcpiPutTable(hdr);
}

/* debug for the ib test physical address behind a kernel virtual address or ~0 */
uint64_t
illumos_kva_pa(const void *va)
{
	pfn_t pfn = hat_getpfnum(kas.a_hat, (caddr_t)va);

	if (pfn == PFN_INVALID)
		return ~0ULL;
	return ptoa((uint64_t)pfn) + ((uintptr_t)va & PAGE_MASK);
}
