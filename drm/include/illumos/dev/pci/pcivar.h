/*
 * openbsd dev/pci/pcivar.h for the drm port on illumos config space of any
 * bus device function goes through the x86 pci access functions illumos uses
 * itself when enumerating pci_getl_func and those
 */
#ifndef _ILLUMOS_PCIVAR_H_
#define _ILLUMOS_PCIVAR_H_
#include <dev/pci/pcireg.h>

typedef struct { uint8_t bus, dev, func; } pcitag_t;
typedef void *pci_chipset_tag_t;		/* unused */
typedef int pci_intr_handle_t;

extern uint32_t (*pci_getl_func)(int, int, int, int);
extern void (*pci_putl_func)(int, int, int, int, uint32_t);

static inline pcireg_t
pci_conf_read(pci_chipset_tag_t pc, pcitag_t tag, int reg)
{
	return (*pci_getl_func)(tag.bus, tag.dev, tag.func, reg);
}

static inline void
pci_conf_write(pci_chipset_tag_t pc, pcitag_t tag, int reg, pcireg_t v)
{
	(*pci_putl_func)(tag.bus, tag.dev, tag.func, reg, v);
}

static inline pcitag_t
pci_make_tag(pci_chipset_tag_t pc, int bus, int dev, int func)
{
	pcitag_t t = { bus, dev, func };
	return t;
}

static inline void
pci_decompose_tag(pci_chipset_tag_t pc, pcitag_t t, int *b, int *d, int *f)
{
	if (b) *b = t.bus;
	if (d) *d = t.dev;
	if (f) *f = t.func;
}

/* walk the capability list returns 1 and the offset if found */
static inline int
pci_get_capability(pci_chipset_tag_t pc, pcitag_t tag, int capid, int *offset,
    pcireg_t *value)
{
	pcireg_t reg;
	unsigned int ofs;

	reg = pci_conf_read(pc, tag, PCI_COMMAND_STATUS_REG);
	if (!(reg & PCI_STATUS_CAPLIST_SUPPORT))
		return 0;
	ofs = PCI_CAPLIST_PTR(pci_conf_read(pc, tag, PCI_CAPLISTPTR_REG));
	while (ofs != 0) {
		reg = pci_conf_read(pc, tag, ofs);
		if (PCI_CAPLIST_CAP(reg) == capid) {
			if (offset) *offset = ofs;
			if (value) *value = reg;
			return 1;
		}
		ofs = PCI_CAPLIST_NEXT(reg);
	}
	return 0;
}

pcireg_t pci_mapreg_type(pci_chipset_tag_t, pcitag_t, int);
int	pci_mapreg_info(pci_chipset_tag_t, pcitag_t, int, pcireg_t, bus_addr_t *,
	    bus_size_t *, int *);

/* what the openbsd glue keeps of a pci attachment */
struct pci_attach_args {
	pci_chipset_tag_t	pa_pc;
	pcitag_t		pa_tag;
	pcireg_t		pa_id, pa_class;
	int			pa_bus, pa_device, pa_function;
	bus_space_tag_t		pa_memt, pa_iot;
	bus_dma_tag_t		pa_dmat;
	pcitag_t		*pa_bridgetag;
};

struct pci_softc { int sc_dummy; pcitag_t *sc_bridgetag; };
#endif
