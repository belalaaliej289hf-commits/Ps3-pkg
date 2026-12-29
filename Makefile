.SUFFIXES:

ifeq ($(strip $(PSL1GHT)),)
$(error "Please set PSL1GHT in your environment. export PSL1GHT=<path/to/PSL1GHT>")
endif

include $(PSL1GHT)/ppu_rules

TARGET		:=	StickmanUltimate
BUILD		:=	build
SOURCES		:=	source
INCLUDES	:=	include

TITLE		:=	Stickman Ultimate PS3
APPID		:=	STKM00001
CONTENTID	:=	UP0001-$(APPID)_00-0000000000000000

CFLAGS		:=	-g -O2 -Wall -mcpu=cell $(MACHDEP) $(INCLUDE)
CXXFLAGS	:=	$(CFLAGS)
LDFLAGS		:=	$(MACHDEP) -Wl,-Map,$(notdir $@).map

LIBS		:=	-lGCM_sys -lrsx -lio -lsysutil -lsysmodule -lm

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
export OFILES	:=	$(CFILES:.c=.o)
export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
				$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
				-I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: all clean pkg

all: $(TARGET).self

pkg: $(TARGET).pkg

$(TARGET).pkg: $(TARGET).self
	@echo "[XMB] Generating ICON0.PNG and PIC1.PNG..."
	@python3 -c 'import zlib, struct; \
	def png(w,h,r,g,b): \
		raw = b"".join(b"\x00" + bytes([r,g,b])*w for _ in range(h)); \
		def chunk(t,d): return struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d)&0xffffffff); \
		return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB",w,h,8,2,0,0,0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""); \
	open("ICON0.PNG","wb").write(png(320,176,180,20,20)); \
	open("PIC1.PNG","wb").write(png(1920,1080,15,15,25))'
	@$(MAKE_FSELF_NPDRM) $(TARGET).elf EBOOT.BIN
	@$(SFO) --title "$(TITLE)" --appid "$(APPID)" -f $(SFOXML) PARAM.SFO
	@mkdir -p pkg/USRDIR
	@cp PARAM.SFO pkg/
	@cp ICON0.PNG pkg/
	@cp PIC1.PNG pkg/
	@cp EBOOT.BIN pkg/USRDIR/
	@$(PKG) --contentid $(CONTENTID) pkg/ $(TARGET).pkg

$(TARGET).self: $(TARGET).elf
	@$(STRIP) $< -o $(BUILD)/$(TARGET).stripped.elf
	@$(SPRX) $(BUILD)/$(TARGET).stripped.elf
	@$(FSELF) $(BUILD)/$(TARGET).stripped.elf $@

$(TARGET).elf: $(BUILD) $(OFILES)
	@$(LD) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

$(BUILD):
	@mkdir -p $@

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).self $(TARGET).pkg EBOOT.BIN PARAM.SFO ICON0.PNG PIC1.PNG pkg *.map

%.o: $(SOURCES)/%.c
	@$(CC) $(CFLAGS) -c $< -o $@
