# builds the port as an illumos kernel module gmake -f tools/Makefile amdgpu
# run it on oi from the repo root with gcc 14 the module ends up as ./amdgpu
D = $(CURDIR)/drm
INCS := -I$(D)/include/illumos $(shell sed 's|\$$D|$(D)|' tools/includes.txt)
CFLAGS = -m64 -O2 -std=gnu11 -D_KERNEL -D_SYSCALL32 -D_DDI_STRICT -D__illumos__ \
	-mcmodel=kernel -mno-red-zone -ffreestanding -fno-builtin -fno-strict-aliasing \
	-fno-asynchronous-unwind-tables -fno-omit-frame-pointer -mno-mmx -mno-sse -mno-sse2 -mno-avx -mno-80387 -mno-fp-ret-in-387 \
	-include $(D)/include/illumos/obsd.h -w -Werror=implicit-function-declaration \
	-Werror=incompatible-pointer-types -Werror=int-conversion -Wno-error=incompatible-pointer-types
# sse only for the dc float math files same list as linux anywhere else gcc would use
# xmm registers outside kernel_fpu_begin end and mess up user fpu state or trap
FP = -mhard-float -msse -msse2
FPFILES := $(shell cat tools/fpfiles.txt)
SRCS := $(shell cat tools/files.txt)
OBJS := $(addprefix obj/,$(SRCS:.c=.o))
all: $(OBJS)
obj/%.o: drm/%.c
	@mkdir -p $(dir $@)
	@gcc $(CFLAGS) $(if $(filter $(notdir $<),$(FPFILES)),$(FP)) $(INCS) -c $< -o $@ 2> $@.err || { echo "FAIL $<"; false; }

amdgpu: $(OBJS)
	ld -r -o $@ $(OBJS)
