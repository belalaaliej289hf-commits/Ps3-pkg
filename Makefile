.SUFFIXES:

ifeq ($(strip $(PSL1GHT)),)
export PS3DEV := /opt/ps3dev
export PSL1GHT := $(PS3DEV)/psl1ght
endif

export PATH := $(PATH):$(PS3DEV)/bin:$(PS3DEV)/ppu/bin:$(PS3DEV)/spu/bin:$(PSL1GHT)/bin

include $(PSL1GHT)/ppu_rules

TARGET      := StickmanUltimate
BUILD       := build
SOURCES     := source
INCLUDES    := include

TITLE       := Stickman Ultimate PS3
APPID       := STKM00001
CONTENTID   := UP0001-$(APPID)_00-0000000000000000
PKGFILES    := ICON0.PNG PIC1.PNG

CFLAGS      := -g -O2 -Wall -mcpu=cell $(MACHDEP) $(INCLUDE)
CXXFLAGS    := $(CFLAGS)
LDFLAGS     := $(MACHDEP) -Wl,-Map,$(notdir $@).map

LIBS        := -lrsx -lgcm_sys -lio -lsysutil -lsysmodule -lrt -llv2 -lm

CFILES      := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
OFILES      := $(CFILES:.c=.o)

export VPATH := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)

.PHONY: all clean pkg

all: $(BUILD) $(TARGET).self

$(BUILD):
	@[ -d $@ ] || mkdir -p $@

$(TARGET).elf: $(addprefix $(BUILD)/,$(OFILES))
	@echo "Linking $@..."
	@$(CC) $(LDFLAGS) $^ $(LIBPATHS) $(LIBS) -o $@

$(BUILD)/%.o: %.c
	@echo "Compiling $<..."
	@$(CC) $(CFLAGS) -c $< -o $@

pkg: all
	@echo "Creating PKG..."
	@$(FSELF) -n $(TARGET).self EBOOT.BIN
	@$(SFO) --title "$(TITLE)" --appid "$(APPID)" -f $(PSL1GHT)/bin/sfo.xml PARAM.SFO
	@mkdir -p pkg/USRDIR
	@cp EBOOT.BIN pkg/USRDIR/
	@cp PARAM.SFO pkg/
	@cp ICON0.PNG pkg/ 2>/dev/null || true
	@cp PIC1.PNG pkg/ 2>/dev/null || true
	@$(PKG) --contentid $(CONTENTID) pkg/ $(TARGET).pkg

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).self EBOOT.BIN PARAM.SFO pkg *.pkg *.map
