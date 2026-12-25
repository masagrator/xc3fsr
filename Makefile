# Define paths.
PWD := $(shell pwd)
MISC_PATH := $(PWD)/misc
MK_PATH := $(MISC_PATH)/mk
SCRIPTS_PATH := $(MISC_PATH)/scripts
SPECS_PATH := $(MISC_PATH)/specs
NPDM_JSON_PATH := $(MISC_PATH)/npdm-json

# To configure exlaunch, edit config.mk.
include $(PWD)/config.mk

# Define common variables.
NAME := $(shell basename $(PWD))
OUT := $(PWD)/deploy
SD_OUT := atmosphere/contents/$(PROGRAM_ID)/exefs
# `make DEBUG=1`: its own elf / nso (xc3fsr_debug) and output folder (deploy_debug), so the two builds never mix
ifeq ($(DEBUG),1)
NAME := $(NAME)_debug
OUT := $(PWD)/deploy_debug
endif


# Set load kind specific variables.
ifeq ($(LOAD_KIND), Module)
    LOAD_KIND_ENUM := 2
    BINARY_NAME := subsdk9 # TODO: support subsdkX?
    SPECS_NAME := module.specs
    MK_NAME := module.mk
else ifeq ($(LOAD_KIND), AsRtld)
    LOAD_KIND_ENUM := 1
    BINARY_NAME := rtld
    SPECS_NAME := as_rtld.specs
    MK_NAME := as_rtld.mk
else
    $(error LOAD_KIND is invalid, please check config.mk)
endif

.PHONY: clean all

# Built internal C flags variable.
EXL_CFLAGS   := $(C_FLAGS) -DEXL_LOAD_KIND=$(LOAD_KIND) -DEXL_LOAD_KIND_ENUM=$(LOAD_KIND_ENUM) -DEXL_PROGRAM_ID=0x$(PROGRAM_ID)
# `make DEBUG=1`: logging and diagnostics (source/debug, misc/mk/common.mk)
ifeq ($(DEBUG),1)
EXL_CFLAGS   += -DXC3FSR_DEBUG
else
# release: no debug information, so the GNU build id (the module id) hashes only code and data: the full and the public
# source build the identical module from any folder
EXL_CFLAGS   += -g0
RELEASE_ASFLAGS := -g0
endif
# no build folder in the module (__FILE__ in asserts): paths relative to the project
EXL_CFLAGS   += -ffile-prefix-map=$(PWD)/=
EXL_CXXFLAGS := $(CXX_FLAGS)

# Export all of our variables to sub-makes and sub-processes.
export

include $(MK_PATH)/$(MK_NAME)
include $(MK_PATH)/common.mk
include $(MK_PATH)/deploy.mk
include $(MK_PATH)/npdm.mk
