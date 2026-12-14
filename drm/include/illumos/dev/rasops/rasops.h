/* the fields of openbsd rasops_info that the amdgpu console code keeps */
#ifndef _ILLUMOS_RASOPS_H_
#define _ILLUMOS_RASOPS_H_
struct rasops_info {
	void	*ri_bits;
	int	ri_depth, ri_stride, ri_width, ri_height;
	void	*ri_hw;
};
#endif
