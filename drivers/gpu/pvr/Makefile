TOP := $(src)
OUT := $(src)
include $(src)/config_kernel.mk
bridge_base := $(src)/generated/rogue
ccflags-y += -include $(src)/kernel/drivers/staging/imgtec/pvr_string_compat.h -D__linux__ -include $(src)/config_kernel.h -include $(src)/kernel/drivers/staging/imgtec/kernel_config_compatibility.h
include $(src)/services/server/env/linux/Kbuild.mk
obj-m += pvrsrvkm.o
