/*
 * memory and bus parts of the openbsd api for the drm port on illumos
 * struct vm_page bus_space with gfx_private mappings bus_dma with ddi_dma_*
 * the code is in illumos_bus.c
 */
#ifndef _ILLUMOS_VM_H_
#define _ILLUMOS_VM_H_

/* a page the port allocated for ttm or alloc_pages physical and kernel address */
struct vm_page {
	paddr_t		phys_addr;
	void		*kva;
	voff_t		offset;		/* free for the owner ttm keeps its dma here */
	struct vm_page	*hnext;		/* PHYS_TO_VM_PAGE hash chain */
	union { TAILQ_ENTRY(vm_page) queue; } pageq;	/* page lists */
	unsigned int	pg_flags;
	void		*seg;	/* alloc_pages owning bus_dma segment */
};
typedef struct vm_page *vm_page_t;
TAILQ_HEAD(pglist, vm_page);
#define VM_PAGE_TO_PHYS(pg)	((pg)->phys_addr)
struct vm_page	*PHYS_TO_VM_PAGE(paddr_t);
void		*illumos_page_kva(struct vm_page *);

/* ---- bus_space tag unused handle is the kernel virtual address ---- */
typedef int		bus_space_tag_t;
typedef uintptr_t	bus_space_handle_t;
typedef uint64_t	bus_addr_t;
typedef uint64_t	bus_size_t;
#define BUS_SPACE_MAP_CACHEABLE		0x01
#define BUS_SPACE_MAP_LINEAR		0x02
#define BUS_SPACE_MAP_PREFETCHABLE	0x04
int	bus_space_map(bus_space_tag_t, bus_addr_t, bus_size_t, int, bus_space_handle_t *);
void	bus_space_unmap(bus_space_tag_t, bus_space_handle_t, bus_size_t);
#define bus_space_vaddr(t, h)	((void *)(h))
/* returns the physical address our devmap code maps it */
#define bus_space_mmap(t, addr, off, prot, flags)	((paddr_t)((addr) + (off)))
#define bus_space_read_4(t, h, o)	(*(volatile uint32_t *)((h) + (o)))
#define bus_space_write_4(t, h, o, v)	(*(volatile uint32_t *)((h) + (o)) = (v))
#define bus_space_read_region_1(t, h, o, p, n)	memcpy((p), (void *)((h) + (o)), (n))

/* ---- bus_dma ---- */
typedef struct {
	bus_addr_t	ds_addr;
	bus_size_t	ds_len;
	void		*_ds_kva;
	ddi_dma_handle_t _ds_dmah;
	ddi_acc_handle_t _ds_acch;
	size_t		_ds_reallen;
} bus_dma_segment_t;

struct illumos_dma_tag {
	dev_info_t	*dip;
	int		dma64;
};
typedef struct illumos_dma_tag *bus_dma_tag_t;

struct illumos_dmamap {
	ddi_dma_handle_t dmah;
	int		bound;
	int		nsegs_max;
	bus_size_t	dm_mapsize;
	int		dm_nsegs;
	bus_dma_segment_t dm_segs[1];	/* nsegs_max of them */
};
typedef struct illumos_dmamap *bus_dmamap_t;

#define BUS_DMA_WAITOK		0x0000
#define BUS_DMA_NOWAIT		0x0001
#define BUS_DMA_ALLOCNOW	0x0002
#define BUS_DMA_COHERENT	0x0004
#define BUS_DMA_ZERO		0x0008
#define BUS_DMA_NOCACHE		0x0010
#define BUS_DMA_FIXED		0x0020
#define BUS_DMA_64BIT		0x0040
#define BUS_DMASYNC_PREREAD	0
#define BUS_DMASYNC_POSTREAD	0
#define BUS_DMASYNC_PREWRITE	0
#define BUS_DMASYNC_POSTWRITE	0

int	bus_dmamap_create(bus_dma_tag_t, bus_size_t, int, bus_size_t, bus_size_t, int, bus_dmamap_t *);
void	bus_dmamap_destroy(bus_dma_tag_t, bus_dmamap_t);
int	bus_dmamap_load(bus_dma_tag_t, bus_dmamap_t, void *, bus_size_t, void *, int);
int	bus_dmamap_load_raw(bus_dma_tag_t, bus_dmamap_t, bus_dma_segment_t *, int, bus_size_t, int);
void	bus_dmamap_unload(bus_dma_tag_t, bus_dmamap_t);
#define bus_dmamap_sync(t, m, o, l, f)	do { } while (0)	/* x86 is coherent */
int	bus_dmamem_alloc(bus_dma_tag_t, bus_size_t, bus_size_t, bus_size_t, bus_dma_segment_t *, int, int *, int);
#define bus_dmamem_alloc_range(t, s, a, b, sg, n, r, f, lo, hi)	bus_dmamem_alloc(t, s, a, b, sg, n, r, f)
void	bus_dmamem_free(bus_dma_tag_t, bus_dma_segment_t *, int);
int	bus_dmamem_map(bus_dma_tag_t, bus_dma_segment_t *, int, size_t, caddr_t *, int);
#define bus_dmamem_unmap(t, kva, size)	do { } while (0)
#define bus_dmamem_mmap(t, segs, n, off, prot, flags)	((paddr_t)((segs)[0].ds_addr + (off)))

#endif
