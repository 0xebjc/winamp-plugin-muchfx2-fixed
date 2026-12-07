# muchfx 0.9905 (2026 fix) - cross-build of the 32-bit Winamp DSP plug-in
# with MinGW-w64 on Linux:   make        (output: build/dsp_muchfx.dll)
#                            make check  (export/import/resource checks)
#                            make skin   (redraw skins/muchfx_modern_skin.bmp)
#                            make dist   (release/dsp_muchfx_$(VERSION).7z, the download)

CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
WINDRES := $(CROSS)windres
OBJDUMP := $(CROSS)objdump
PYTHON  ?= python3
SEVENZIP ?= 7z
VERSION := 0.9905

# ANSI build (no UNICODE), -O2, all warnings.  -fno-omit-frame-pointer keeps
# EBP frames so a crash dump can be walked without symbols.
CFLAGS  := -m32 -O2 -Wall -Wextra -fno-omit-frame-pointer -fno-strict-aliasing \
           -Iinclude -DWIN32 -DNDEBUG -D_WINDOWS -D_WIN32_WINNT=0x0501
# static libgcc: no libgcc_s / libwinpthread DLL dependency; the .def file
# gives the undecorated export; DEP/ASLR compatible.
LDFLAGS := -m32 -shared -static-libgcc -s \
           -Wl,--enable-stdcall-fixup -Wl,--dynamicbase -Wl,--nxcompat \
           -Wl,--subsystem,windows
LIBS    := -luser32 -lgdi32 -lcomdlg32 -lkernel32

OUT     := build
OBJS    := $(OUT)/muchfx.o $(OUT)/guard.o $(OUT)/muchfx_res.o

all: $(OUT)/dsp_muchfx.dll

$(OUT):
	mkdir -p $(OUT)

$(OUT)/muchfx.o: src/muchfx.c include/dsp.h include/dspold.h include/resource.h include/guard.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/guard.o: src/guard.c include/guard.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/muchfx_res.o: muchfx.rc include/resource.h skins/muchfx_main_skin.bmp \
                     skins/muchfx_fusion_skin.bmp skins/muchfx_modern_skin.bmp | $(OUT)
	$(WINDRES) -F pe-i386 -I. -Iinclude -o $@ $<

$(OUT)/dsp_muchfx.dll: $(OBJS) dsp_muchfx.def
	$(CC) $(LDFLAGS) -o $@ $(OBJS) dsp_muchfx.def $(LIBS)

check: $(OUT)/dsp_muchfx.dll
	$(OBJDUMP) -p $< | grep -E 'file format|DllCharacteristics|DLL Name|winampDSP'
	$(WINDRES) -J coff -i $< -O rc | grep -E 'RT_BITMAP'

# The modern skin is generated (tools/make_modern_skin.py, Pillow); the
# .bmp is kept in the repository, so a normal build does not need Python.
skin:
	$(PYTHON) tools/make_modern_skin.py skins/muchfx_modern_skin.bmp

# The download: one archive to extract into the player's own folder (the one
# that holds winamp.exe or wacup.exe). Everything in it is under Plugins/.
DIST    := release/dsp_muchfx_$(VERSION).7z
STAGE   := $(OUT)/dist

dist: $(OUT)/dsp_muchfx.dll
	rm -rf $(STAGE) $(DIST)
	mkdir -p $(STAGE)/Plugins release
	cp $(OUT)/dsp_muchfx.dll $(STAGE)/Plugins/
	cp skins/winamp-modern-match/dsp_muchfx_skin.bmp $(STAGE)/Plugins/
	cp skins/winamp-modern-match/dsp_muchfx_skin.ini $(STAGE)/Plugins/
	cp docs/dsp_muchfx.txt $(STAGE)/Plugins/
	cat LICENSE > $(STAGE)/Plugins/dsp_muchfx_license.txt
	printf '\n\n' >> $(STAGE)/Plugins/dsp_muchfx_license.txt
	tr -d '\r' < skins/winamp-modern-match/README.txt >> $(STAGE)/Plugins/dsp_muchfx_license.txt
	sed -i 's/$$/\r/' $(STAGE)/Plugins/dsp_muchfx_license.txt
	cd $(STAGE) && $(SEVENZIP) a -t7z -mx=9 ../../$(DIST) Plugins
	rm -rf $(STAGE)

clean:
	rm -f $(OUT)/*.o $(OUT)/dsp_muchfx.dll

.PHONY: all check clean dist skin
