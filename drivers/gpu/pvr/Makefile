TOP := $(srctree)/$(src)
OUT := $(TOP)
include $(TOP)/config_kernel.mk
bridge_base := $(TOP)/generated/rogue
ccflags-y += -include $(TOP)/kernel/drivers/staging/imgtec/pvr_string_compat.h -D__linux__ -include $(TOP)/config_kernel.h -include $(TOP)/kernel/drivers/staging/imgtec/kernel_config_compatibility.h
include $(TOP)/services/server/env/linux/Kbuild.mk
obj-y += pvrsrvkm.o
