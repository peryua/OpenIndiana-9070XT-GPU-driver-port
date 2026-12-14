/*
 * openbsd netbsd sys/device.h for the drm port on illumos a small struct
 * device per driver instance around the illumos dev_info_t
 */
#ifndef _ILLUMOS_SYS_DEVICE_H_
#define _ILLUMOS_SYS_DEVICE_H_

struct cfdriver {
	void		**cd_devs;
	const char	*cd_name;
	int		cd_ndevs;
};

struct device {
	dev_info_t	*dv_dip;
	struct device	*dv_parent;
	struct cfdriver	*dv_cfdriver;
	void		*dv_private;
	int		dv_unit;
	char		dv_xname[16];
};
typedef struct device *device_t;

#define device_private(d)	((d)->dv_private)
#define device_xname(d)		((const char *)(d)->dv_xname)
#define device_unit(d)		((d)->dv_unit)
#define device_parent(d)	((d)->dv_parent)

#define aprint_normal(...)		cmn_err(CE_CONT, __VA_ARGS__)
#define aprint_naive(...)		do { } while (0)
#define aprint_error(...)		cmn_err(CE_WARN, __VA_ARGS__)
#define aprint_normal_dev(d, fmt, ...)	cmn_err(CE_CONT, "%s: " fmt, device_xname(d), ##__VA_ARGS__)
#define aprint_error_dev(d, fmt, ...)	cmn_err(CE_WARN, "%s: " fmt, device_xname(d), ##__VA_ARGS__)
#endif
