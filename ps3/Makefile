# Pokémon Colosseum on the PS3 with PSL1GHT (ppu-gcc 7.2). Run it through ps3/build.sh.
ifeq ($(strip $(PS3DEV)),)
$(error "PS3DEV is not set")
endif
PREFIX := $(PS3DEV)/ppu/bin/ppu-
CC     := $(PREFIX)gcc
BUILD  ?= build
ROOT   := ..
PLUGIN := $(BUILD)/ptr32.so
ARCH   := -mcpu=cell -mhard-float

# 4-byte pointers in memory, as on the GameCube (tools/ptr32): the disc's data and the game's raw offsets fit.
# Structs of up to 8 bytes come back in r3: some callers declare them as integers.
PTR32  := -fplugin=$(PLUGIN) -msvr4-struct-return
CFLAGS := -std=gnu89 -O2 $(ARCH) -ffunction-sections -fdata-sections -fno-strict-aliasing -fno-common -fwrapv \
          -funsigned-char -fno-builtin -fno-math-errno -w -DTARGET_PS3 -DBUILD_VERSION=0 -DVERSION_GC6E01 -DNDEBUG=1

# The game's Japanese strings are Shift-JIS (CP932), as in main.dol.
GAME_FLAGS := $(CFLAGS) -fexec-charset=CP932 $(PTR32) -mminimal-toc -include ps3_game.h -Iinclude -I$(ROOT)/include -I$(ROOT) -I$(ROOT)/src

.PHONY: all objs port
all: $(BUILD)/colosseum.pkg

-include $(BUILD)/game.mk

objs: $(GAME_OBJS)

# main.dol's data at its GameCube distances (tools/genld.py), then every other section as usual.
$(BUILD)/gcdata.ld: $(GAME_OBJS) tools/genld.py tools/layout.py $(ROOT)/config/GC6E01/symbols.txt
	python3 tools/genld.py $(ROOT)/config/GC6E01/symbols.txt $@ $(GAME_OBJS) > $(BUILD)/genld.log
	@tail -1 $(BUILD)/genld.log

$(PLUGIN): tools/ptr32/ptr32.cc
	@mkdir -p $(dir $@)
	g++ -std=gnu++98 -fno-rtti -fPIC -shared -O1 -w -I$$($(CC) -print-file-name=plugin)/include -o $@ $<

$(BUILD)/game.mk: sources.txt tools/gamemk.py
	@mkdir -p $(BUILD)
	python3 tools/gamemk.py sources.txt $(BUILD) > $@

# The port (GPL-2.0-or-later) and the SDK's GX library. PORT32 meets the game's structs, so it has its pointers;
# CELL is the PSL1GHT side, with 8-byte ones. PORT_CFLAGS must stay "=": PORT_EXTRA is set per object.
PORT32 := $(addprefix os/,alarm.c globals.c heap.c intr.c mem.c options.c os.c ostime.c ppcarch.c thread.c va.c) \
          $(addprefix gx/,fifo.c gp.c backend.c tevgen.c fpgen.c xfgen.c vpgen.c vtx.c texdec.c icons.c consoles.c vxjob.c texjob.c) \
          dvd/dvd.c vi/vi.c pad/pad.c pad/menu.c pad/look.c $(addprefix sdk/,mtx.c trig.c card.c thp.c ar.c si.c gxextra.c) $(addprefix audio/,ai.c dsp.c reverb.c) \
          $(wildcard dolphin/src/*/*.c game/*.c)
CELL   := $(addprefix os/,sync_cell.c sys_cell.c udplog_cell.c) gx/rsxdev_cell.c gx/vxjob_cell.c \
          pad/pad_cell.c pad/gcadapter_cell.c audio/aiout_cell.c sdk/gbalink_cell.c $(if $(LINKTEST),sdk/linktest_cell.c)
PORT_OBJS := $(patsubst %.c,$(BUILD)/port/%.o,$(PORT32) $(CELL)) $(BUILD)/port/os/setjmp.o $(BUILD)/port/vx_spu_elf.o $(BUILD)/port/tx_spu_elf.o \
             $(BUILD)/port/smooth_spu_elf.o $(BUILD)/port/twin_spu_elf.o $(BUILD)/port/consoles_bin.o $(BUILD)/port/title_bin.o $(BUILD)/port/relfuncs.o
PORT_CFLAGS = -std=gnu11 -O2 $(ARCH) -ffunction-sections -fdata-sections -fno-strict-aliasing -fno-common \
               -mminimal-toc -Wall -Wno-unused -Wno-missing-braces -Wno-parentheses -Wno-maybe-uninitialized \
               -DTARGET_PS3 -DTARGET_PC -Iinclude -Idolphin/include -I$(PS3DEV)/ppu/include $(PORT_EXTRA)

port: $(PORT_OBJS)
$(patsubst %.c,$(BUILD)/port/%.o,$(PORT32)): PORT_EXTRA := $(PTR32)
$(patsubst %.c,$(BUILD)/port/%.o,$(PORT32)): $(PLUGIN)
# The only fused operations of newlib's sinef replica are its own fmas.
$(BUILD)/port/sdk/trig.o: PORT_EXTRA := $(PTR32) -ffp-contract=off

# DEBUG=1 sends the log by UDP to PS3_LOG_IP, LOGFILE=1 writes it to USRDIR/log.txt (os/udplog.h).
# LINKTEST=1 adds the delay test for a Game Boy Advance link to a PSP (sdk/linktest.h).
LOGFLAGS := $(if $(DEBUG),-DPS3_UDPLOG) $(if $(LOGFILE),-DPS3_LOGFILE) $(if $(LINKTEST),-DPS3_LINKTEST)
$(BUILD)/port/os/udplog_cell.o $(BUILD)/port/os/sys_cell.o: PORT_EXTRA := $(LOGFLAGS)
# The stamp changes with the flags, so a switch of DEBUG, LOGFILE or LINKTEST rebuilds the objects.
$(BUILD)/port/os/udplog_cell.o $(BUILD)/port/os/sys_cell.o: $(BUILD)/logflags
$(BUILD)/logflags: FORCE
	@mkdir -p $(BUILD)
	@echo '$(LOGFLAGS)' | cmp -s - $@ || echo '$(LOGFLAGS)' > $@
FORCE:

$(BUILD)/port/%.o: %.c
	@mkdir -p $(dir $@)
	@$(CC) $(PORT_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/port/relfuncs.o: tools/relfuncs.py relfuncs.txt $(ROOT)/config/GC6E01/symbols.txt $(PLUGIN)
	@mkdir -p $(dir $@)
	python3 tools/relfuncs.py $(ROOT)/config/GC6E01/symbols.txt relfuncs.txt $(BUILD)/port/relfuncs.c
	$(CC) $(PORT_CFLAGS) $(PTR32) -c $(BUILD)/port/relfuncs.c -o $@

$(BUILD)/port/os/setjmp.o: os/setjmp.S
	@mkdir -p $(dir $@)
	$(CC) $(ARCH) -c $< -o $@

# The vertex program for the SPU (gx/vxjob.h).
SPU_CC := $(PS3DEV)/spu/bin/spu-gcc
$(BUILD)/spu/vx_spu.elf: gx/vxspu.c gx/vxspu_cell.c gx/vx_shared.h gx/vtx_step.h gx/vxspu_io.h
	@mkdir -p $(dir $@)
	$(SPU_CC) -O2 -Wall -ffunction-sections -fdata-sections -I$(PS3DEV)/spu/include -Wl,--gc-sections -s \
	    gx/vxspu.c gx/vxspu_cell.c -L$(PS3DEV)/spu/lib -lsputhread -o $@
# The texture program for the SPU (gx/texjob.h).
$(BUILD)/spu/tx_spu.elf: gx/txspu.c gx/texdec.c gx/texdec.h gx/vxspu_cell.c gx/tx_shared.h gx/vxspu_io.h
	@mkdir -p $(dir $@)
	$(SPU_CC) -O2 -Wall -ffunction-sections -fdata-sections -Idolphin/include -I$(PS3DEV)/spu/include \
	    -Wl,--gc-sections -s gx/txspu.c gx/texdec.c gx/vxspu_cell.c -L$(PS3DEV)/spu/lib -lsputhread -o $@
# The antialiasing program for three SPUs (dev_smooth).
$(BUILD)/spu/smooth_spu.elf: gx/smoothspu.c gx/smooth_shared.h
	@mkdir -p $(dir $@)
	$(SPU_CC) -O3 -Wall -ffunction-sections -fdata-sections -fno-strict-aliasing -I$(PS3DEV)/spu/include \
	    -Wl,--gc-sections -s gx/smoothspu.c -L$(PS3DEV)/spu/lib -lsputhread -o $@
$(BUILD)/spu/twin_spu.elf: gx/twinspu.c gx/vxspu_cell.c gx/twin_shared.h gx/vxspu_io.h
	@mkdir -p $(dir $@)
	$(SPU_CC) -O2 -Wall -ffunction-sections -fdata-sections -fno-strict-aliasing -I$(PS3DEV)/spu/include \
	    -Wl,--gc-sections -s gx/twinspu.c gx/vxspu_cell.c -L$(PS3DEV)/spu/lib -lsputhread -o $@
$(BUILD)/port/%_spu_elf.o: $(BUILD)/spu/%_spu.elf
	@mkdir -p $(dir $@)
	cd $(dir $<) && bin2s -a 128 $(notdir $<) > ../port/$*_spu_elf.S
	$(CC) $(ARCH) -x assembler-with-cpp -c $(BUILD)/port/$*_spu_elf.S -o $@

# The pictures of gx/consoles.c and gx/icons.c.
$(BUILD)/port/%_bin.o: gx/%.bin
	@mkdir -p $(dir $@)
	cd gx && bin2s -a 128 $*.bin > ../$(BUILD)/port/$*_bin.S
	$(CC) $(ARCH) -x assembler-with-cpp -c $(BUILD)/port/$*_bin.S -o $@

# The game's calls that go to game/timers.c, screen.c, sprites.c, capture.c, buttons.c, tasks.c, sounds.c and gba.c.
COMMA := ,
TIMED := gsParticleUpdateAll gsParticleUpdate gsParticleDraw GSmodelAdvanceAll GSmodelApplyAll GSmodelDrawAll \
         _distortionRender _envMapUpdate
SCREEN := GXSetViewport GXSetViewportJitter GXSetScissor GXSetProjection GXCopyDisp THPPlayerDrawCurrentFrame \
          HSD_ShadowStartRender gfxWorldToScreen gfxProjectPoint
SPRITES := spriteSetEnv GSgfxDrawScene GSmemFree winSpriteDraw
TEXT := GSmsgOpen GSmsgClose
MODELS := floorOpenObject HSD_JObjDispAll GSmodelParse GSresGetResource
TASKS := GSgappUpdate GSgfxSetFrameInterval HSD_CObjSetCurrent
SOUNDS := soundStartFX
GBA := gbaCmdUpload22 gbaCmdSendWords gbaCmdUpload66 gbaCmdSend77 gbaCmdUpload88 gbaCmdRecv99Locked gbaCmdRecv33Locked \
       gbaCmdHandshakeA gbaCmdHandshakeB gbaCmdPing60 gbaCmdReadKeys gbaCmdKeepAlive gbaCmdPollWord gbaCmdWaitReady \
       gbaCmdWaitReadyB _AGB_EntryGetStatus__FlPUl pkjbResetLink pkjbUploadStep
LIBS := -lrsx -lgcm_sys -lio -lusb -laudio -lsysutil -lsysmodule -lnetctl -lnet -llv2 -lrt -lm
$(BUILD)/colosseum.elf: $(PORT_OBJS) $(GAME_OBJS) $(BUILD)/gcdata.ld colosseum.ld
	$(CC) $(ARCH) -L$(PS3DEV)/ppu/lib -T colosseum.ld -Wl,--no-multi-toc -Wl,--gc-sections \
	    $(addprefix -Wl$(COMMA)--wrap=,$(TIMED) $(SCREEN) $(SPRITES) $(TEXT) $(MODELS) $(TASKS) $(SOUNDS) $(GBA)) -Wl,-Map,$(BUILD)/colosseum.map $(LDEXTRA) $(PORT_OBJS) $(GAME_OBJS) $(LIBS) -o $@

APPID     := PKMC00001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
$(BUILD)/colosseum.pkg: $(BUILD)/colosseum.elf ICON0.PNG
	$(PREFIX)strip $< -o $(BUILD)/colosseum.strip.elf
	sprxlinker $(BUILD)/colosseum.strip.elf
	fself $(BUILD)/colosseum.strip.elf $(BUILD)/EBOOT.BIN
	@mkdir -p $(BUILD)/pkg/USRDIR
	cp ICON0.PNG $(BUILD)/pkg/ICON0.PNG
	make_self_npdrm $(BUILD)/colosseum.strip.elf $(BUILD)/pkg/USRDIR/EBOOT.BIN $(CONTENTID) > /dev/null
	sfo --title "Pokemon Colosseum" --appid "$(APPID)" -f $(PS3DEV)/bin/sfo.xml $(BUILD)/pkg/PARAM.SFO
	pkg --contentid $(CONTENTID) $(BUILD)/pkg/ $@ > /dev/null

-include $(PORT_OBJS:.o=.d)
