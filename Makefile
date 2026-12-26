# SPDX-License-Identifier: MIT
# Minecraft: Legacy Console Edition DS — From-Scratch 4 MB Nintendo DS Engine (BlocksDS 2.1.0)

export BLOCKSDS            ?= /opt/wonderful/thirdparty/blocksds/core
export BLOCKSDSEXT         ?= /opt/wonderful/thirdparty/blocksds/external
export WONDERFUL_TOOLCHAIN ?= /opt/wonderful
ARM_NONE_EABI_PATH         ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/

NAME          := Blockgame
GAME_TITLE    := Blockgame
GAME_AUTHOR   := Kubusiak
ICON          := icon.bmp

BUILDDIR := build
ELF      := $(BUILDDIR)/$(NAME).elf
MAP      := $(BUILDDIR)/$(NAME).map
ROM      := $(NAME).nds
ARM7ELF  := $(BLOCKSDS)/sys/arm7/main_core/arm7_minimal.elf

PREFIX   := $(ARM_NONE_EABI_PATH)arm-none-eabi-
CC       := $(PREFIX)gcc
CXX      := $(PREFIX)g++
LD       := $(PREFIX)gcc
NDSTOOL  := $(BLOCKSDS)/tools/ndstool/ndstool

ifeq ($(VERBOSE),1)
V :=
else
V := @
endif

SRCDIRS     := src src/core src/audio src/video src/world src/player src/ui
NITROFSDIR  := nitrofiles
SOURCES_CPP := $(foreach d,$(SRCDIRS),$(wildcard $(d)/*.cpp))
OBJS        := $(patsubst src/%.cpp,$(BUILDDIR)/obj/%.o,$(SOURCES_CPP))
DEPS        := $(OBJS:.o=.d)

DEFINES := -D__NDS__ -D__BLOCKSDS__ -DARM9 -DPICOLIBC_INTEGER_PRINTF_SCANF $(EXTRA)
ARCH    := -mthumb -mcpu=arm946e-s+nofp
SPECS   := $(BLOCKSDS)/sys/crts/ds_arm9.specs

INCLUDES := -Isrc -I$(BLOCKSDS)/libs/libnds/include
LIBDIRS  := -L$(BLOCKSDS)/libs/libnds/lib
LIBS     := -lnds9

CFLAGS   := -g -Wall -Wextra $(INCLUDES) $(DEFINES) $(ARCH) -O2 -fomit-frame-pointer \
            -ffunction-sections -fdata-sections -specs=$(SPECS)
CXXFLAGS := $(CFLAGS) -std=gnu++17 -fno-rtti -fno-exceptions -fno-threadsafe-statics
LDFLAGS  := $(ARCH) $(LIBDIRS) -Wl,-Map,$(MAP) -Wl,--gc-sections $(DEFINES) \
            -Wl,--start-group $(LIBS) -lstdc++ -lc -Wl,--end-group -specs=$(SPECS)

# Compile hot 3D/world engine loops in 32-bit ARM -O3 for locked 30 FPS on 67 MHz ARM946E-S!
$(BUILDDIR)/obj/world/World.o: CXXFLAGS += -marm -O3
$(BUILDDIR)/obj/world/Chunk.o: CXXFLAGS += -marm -O3
$(BUILDDIR)/obj/world/WorldGen.o: CXXFLAGS += -marm -O3
$(BUILDDIR)/obj/video/Renderer3D.o: CXXFLAGS += -marm -O3

# Compile cold UI/audio/save code with -Os for compact Thumb footprint on 4 MB DS
$(BUILDDIR)/obj/ui/%.o: CXXFLAGS += -Os
$(BUILDDIR)/obj/audio/%.o: CXXFLAGS += -Os
$(BUILDDIR)/obj/world/WorldSave.o: CXXFLAGS += -Os
$(BUILDDIR)/obj/video/PngLoader.o: CXXFLAGS += -Os

.PHONY: all clean size

all: $(ROM)

NITROFS_FILES := $(wildcard $(NITROFSDIR)/*/* $(NITROFSDIR)/*/*/*)

$(ROM): $(ELF) $(ARM7ELF) $(ICON) $(NITROFS_FILES)
	@echo "  NDSTOOL $@"
	$(V)$(NDSTOOL) -c $@ -7 $(ARM7ELF) -9 $(ELF) -d $(NITROFSDIR) \
	    -b $(ICON) "$(GAME_TITLE);$(GAME_AUTHOR)"

$(ELF): $(OBJS)
	@echo "  LD      $@"
	$(V)$(LD) -o $@ $(OBJS) $(LDFLAGS)

$(BUILDDIR)/obj/%.o: src/%.cpp
	@echo "  CXX     $<"
	@mkdir -p $(@D)
	$(V)$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

size: $(ELF)
	@$(PREFIX)size $(ELF)
	@$(PREFIX)size -A $(ELF) | grep -E "(\.text|\.rodata|\.data|\.bss|\.itcm|\.sbss)"

clean:
	@echo "  CLEAN"
	$(V)rm -rf $(BUILDDIR) $(ROM)

-include $(DEPS)
