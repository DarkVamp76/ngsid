# ngSid - NextGenSid
#
# Playback uses libsidplayfp (cycle exact 6510/VIC-II/CIA, PSID and RSID) with ngSid's own
# VacSid style synth as the SID emulation. `make` downloads, verifies and builds libsidplayfp
# once (needs curl or wget, tar, a C++ compiler and make), then builds ngSid.
CC       ?= cc
CXX      ?= c++
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra
CXXFLAGS ?= -std=c++11 -O2 -Wall
LDFLAGS  ?= -static-libstdc++ -static-libgcc
LDLIBS   = -lm
PREFIX   ?= /usr/local

RFP_VER    = 1.3.0
RFP_SHA256 = 6de8880dcfc11b993107f71b538262f08ae07fd0e595297ce776f641b5435b38
RFP_URL    = https://github.com/libsidplayfp/libresidfp/releases/download/v$(RFP_VER)/libresidfp-$(RFP_VER).tar.gz
RFP_TAR    = third_party/libresidfp-$(RFP_VER).tar.gz
RFP_INST   = third_party/residfp
RFP_LIB    = $(RFP_INST)/lib/libresidfp.a

LSP_VER    = 3.1.2
LSP_SHA256 = 6d16c20e523ac4d3e385531dafe247a830b59bcb4eb73a557f15cf4e7ae6da84
LSP_URL    = https://github.com/libsidplayfp/libsidplayfp/releases/download/v$(LSP_VER)/libsidplayfp-$(LSP_VER).tar.gz
LSP_TAR    = third_party/libsidplayfp-$(LSP_VER).tar.gz
LSP_SRC    = third_party/libsidplayfp-$(LSP_VER)
LSP_BUILD  = third_party/build
LSP_LIB    = $(LSP_BUILD)/src/.libs/libsidplayfp.a
LSP_INC    = -I$(RFP_INST)/include -I$(LSP_SRC)/src -I$(LSP_BUILD)/src -I$(LSP_BUILD) -I$(LSP_SRC)/src/sidplayfp -I$(LSP_BUILD)/src/sidplayfp -I$(LSP_SRC)/src/builders/residfp-builder -I$(LSP_BUILD)/src/builders/residfp-builder/residfp -I$(LSP_SRC)/src/builders/residfp-builder/residfp -DHAVE_CONFIG_H

OBJ_DIR  = build
SYNTH    = $(OBJ_DIR)/ngsid.o
PSIDINFO = $(OBJ_DIR)/psid.o
LSPOBJ   = $(OBJ_DIR)/engine.o $(OBJ_DIR)/ngsid-emu.o $(OBJ_DIR)/ngsid-builder.o
GUIOBJ   = $(OBJ_DIR)/main.o $(OBJ_DIR)/hvsc.o $(OBJ_DIR)/gfx_gl.o

all: ngSid

# ---- libresidfp + libsidplayfp (downloaded, verified, built statically; libsidplayfp 3 takes the
#      reSIDfp emulation from the separate libresidfp, found through its pkg-config file) --------
$(RFP_TAR):
	mkdir -p third_party
	if command -v curl >/dev/null 2>&1; then curl -fsSL -o $@.part $(RFP_URL); \
	else wget -q -O $@.part $(RFP_URL); fi
	echo "$(RFP_SHA256)  $@.part" | sha256sum -c - >/dev/null || { rm -f $@.part; echo "libresidfp checksum mismatch"; exit 1; }
	mv $@.part $@

$(RFP_LIB): $(RFP_TAR)
	rm -rf third_party/libresidfp-$(RFP_VER) third_party/rfp-build $(RFP_INST)
	tar -xzf $(RFP_TAR) -C third_party
	mkdir -p third_party/rfp-build
	cd third_party/rfp-build && ../libresidfp-$(RFP_VER)/configure --disable-shared --enable-static --prefix=$(abspath $(RFP_INST)) >/dev/null
	$(MAKE) -C third_party/rfp-build -j$$(nproc 2>/dev/null || echo 2) >/dev/null
	$(MAKE) -C third_party/rfp-build install >/dev/null

$(LSP_TAR):
	mkdir -p third_party
	if command -v curl >/dev/null 2>&1; then curl -fsSL -o $@.part $(LSP_URL); \
	else wget -q -O $@.part $(LSP_URL); fi
	echo "$(LSP_SHA256)  $@.part" | sha256sum -c - >/dev/null || { rm -f $@.part; echo "libsidplayfp checksum mismatch"; exit 1; }
	mv $@.part $@

$(LSP_LIB): $(LSP_TAR) $(RFP_LIB)
	rm -rf $(LSP_SRC) $(LSP_BUILD)
	tar -xzf $(LSP_TAR) -C third_party
	mkdir -p $(LSP_BUILD)
	cd $(LSP_BUILD) && PKG_CONFIG_LIBDIR=$(abspath $(RFP_INST))/lib/pkgconfig PKG_CONFIG_PATH= ../libsidplayfp-$(LSP_VER)/configure --disable-shared --enable-static \
		--without-exsid --without-usbsid --disable-tests >/dev/null
	$(MAKE) -C $(LSP_BUILD) -j$$(nproc 2>/dev/null || echo 2) >/dev/null

deps: $(RFP_LIB) $(LSP_LIB)

# ---- objects ---------------------------------------------------------------------------------
$(OBJ_DIR):
	mkdir -p $@

$(SYNTH): ngsid.c ngsid.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c -o $@ ngsid.c

$(PSIDINFO): psid.c psid.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c -o $@ psid.c

VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)

$(OBJ_DIR)/version.h: FORCE | $(OBJ_DIR)
	@echo '#define NGSID_VERSION "$(VERSION)"' > $@.tmp; if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

FORCE:

$(OBJ_DIR)/main.o: gui/main.c gui/c64.inc gui/u64.inc gui/gfx.h gui/font_data.h gui/icon_data.h gui/hvsc.h psid.h ngsid.h lsp/engine.h $(OBJ_DIR)/version.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -I. -Igui -I$(OBJ_DIR) $$(pkg-config --cflags sdl2) -c -o $@ gui/main.c

$(OBJ_DIR)/hvsc.o: gui/hvsc.c gui/hvsc.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -Igui -c -o $@ gui/hvsc.c

$(OBJ_DIR)/gfx_gl.o: gui/gfx_gl.c gui/gfx.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -Igui $$(pkg-config --cflags sdl2) -c -o $@ gui/gfx_gl.c

$(OBJ_DIR)/engine.o: lsp/engine.cpp lsp/engine.h lsp/ngsid-emu.h lsp/ngsid-builder.h ngsid.h $(LSP_LIB) | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(LSP_INC) -I. -Ilsp -c -o $@ lsp/engine.cpp

$(OBJ_DIR)/ngsid-emu.o: lsp/ngsid-emu.cpp lsp/ngsid-emu.h ngsid.h $(LSP_LIB) | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(LSP_INC) -I. -Ilsp -c -o $@ lsp/ngsid-emu.cpp

$(OBJ_DIR)/ngsid-builder.o: lsp/ngsid-builder.cpp lsp/ngsid-builder.h lsp/ngsid-emu.h ngsid.h $(LSP_LIB) | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(LSP_INC) -I. -Ilsp -c -o $@ lsp/ngsid-builder.cpp

# ---- programs --------------------------------------------------------------------------------
ngSid: $(GUIOBJ) $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB)
	$(CXX) $(LDFLAGS) -o $@ $(GUIOBJ) $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB) $(RFP_LIB) $$(pkg-config --libs sdl2) $(LDLIBS)

install: ngSid
	install -Dm755 ngSid $(DESTDIR)$(PREFIX)/bin/ngSid
	install -Dm644 packaging/ngsid.desktop $(DESTDIR)$(PREFIX)/share/applications/ngsid.desktop
	install -Dm644 packaging/ngsid-link.desktop $(DESTDIR)$(PREFIX)/share/applications/ngsid-link.desktop
	install -Dm644 packaging/ngsid.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/ngsid.svg
	for n in 32 48 64 128 256 512; do \
		install -Dm644 packaging/icons/ngsid-$$n.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${n}x$${n}/apps/ngsid.png; \
	done
	install -Dm644 packaging/ngsid.metainfo.xml $(DESTDIR)$(PREFIX)/share/metainfo/ngsid.metainfo.xml
ifeq ($(DESTDIR),)
	-gtk-update-icon-cache -q -t -f $(PREFIX)/share/icons/hicolor 2>/dev/null
	-update-desktop-database -q $(PREFIX)/share/applications 2>/dev/null
endif

# ---- self-tests (no SDL2 needed) -----------------------------------------------------------
ngsid_test: tests/test_synth.c ngsid.c ngsid.h
	$(CC) $(CFLAGS) -o $@ tests/test_synth.c ngsid.c $(LDLIBS)

hvsc_test: tests/test_hvsc.c gui/hvsc.c gui/hvsc.h
	$(CC) $(CFLAGS) -o $@ tests/test_hvsc.c gui/hvsc.c

engine_test: tests/test_engine.c psid.h $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB)
	$(CC) $(CFLAGS) -I. -Ilsp -c -o $(OBJ_DIR)/test_engine.o tests/test_engine.c
	$(CXX) $(LDFLAGS) -o $@ $(OBJ_DIR)/test_engine.o $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB) $(RFP_LIB) $(LDLIBS)

render_wav: tools/render_wav.c psid.h $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB)
	$(CC) $(CFLAGS) -I. -Ilsp -c -o $(OBJ_DIR)/render_wav.o tools/render_wav.c
	$(CXX) $(LDFLAGS) -o $@ $(OBJ_DIR)/render_wav.o $(PSIDINFO) $(SYNTH) $(LSPOBJ) $(LSP_LIB) $(RFP_LIB) $(LDLIBS)

check: ngsid_test hvsc_test engine_test
	./ngsid_test
	./hvsc_test
	./engine_test

# ---- WebAssembly build (Emscripten + the shared ngweb kit checked out next to this folder) ---------------
# 1) make web-deps   builds libsidplayfp for the browser into build-web/lsp (once)
# 2) make web        builds build/web/index.html (+ .js/.wasm)
NGWEB       ?= ../ngweb
WEB_LSP     = build-web/lsp
WEB_LSP_LIB = $(WEB_LSP)/src/.libs/libsidplayfp.a
WEB_RFP     = build-web/residfp
WEB_RFP_LIB = $(WEB_RFP)/lib/libresidfp.a
WEB_LSP_INC = $(subst $(RFP_INST),$(WEB_RFP),$(subst $(LSP_BUILD),$(WEB_LSP),$(LSP_INC)))
WEB_SRC     = gui/main.c gui/hvsc.c gui/gfx_gl.c psid.c ngsid.c lsp/engine.cpp lsp/ngsid-emu.cpp lsp/ngsid-builder.cpp

# the browser build has its own copies of the sources: libresidfp builds its filter tables in threads,
# which the browser does not have here, so that copy builds them in the calling thread
$(WEB_RFP_LIB): $(RFP_TAR)
	rm -rf build-web/rfp-src build-web/rfp-build $(WEB_RFP) && mkdir -p build-web/rfp-src build-web/rfp-build
	tar -xzf $(RFP_TAR) -C build-web/rfp-src
	sed -i -E 's/^    sidThread thd[A-Za-z]+\((filter[A-Za-z]+)\);/    \1();/; /thd[A-Za-z]+\.join\(\);/d' build-web/rfp-src/libresidfp-$(RFP_VER)/src/FilterModelConfig6581.cpp build-web/rfp-src/libresidfp-$(RFP_VER)/src/FilterModelConfig8580.cpp
	cd build-web/rfp-build && emconfigure ../rfp-src/libresidfp-$(RFP_VER)/configure --host=wasm32-unknown-emscripten --disable-shared --enable-static \
		--prefix=$(abspath $(WEB_RFP)) CXXFLAGS="-O2 -fexceptions"
	cd build-web/rfp-build && emmake $(MAKE) -j$$(nproc 2>/dev/null || echo 2) && emmake $(MAKE) install

$(WEB_LSP_LIB): $(LSP_TAR) $(WEB_RFP_LIB)
	rm -rf $(WEB_LSP) && mkdir -p $(WEB_LSP)
	test -d $(LSP_SRC) || tar -xzf $(LSP_TAR) -C third_party
	cd $(WEB_LSP) && emconfigure ../../$(LSP_SRC)/configure --host=wasm32-unknown-emscripten --disable-shared --enable-static \
		--without-exsid --without-usbsid --disable-tests CXXFLAGS="-O2 -fexceptions" \
		RESIDFP_CFLAGS="-I$(abspath $(WEB_RFP))/include" RESIDFP_LIBS="-L$(abspath $(WEB_RFP))/lib -lresidfp"
	cd $(WEB_LSP) && emmake $(MAKE) -j$$(nproc 2>/dev/null || echo 2)

web-deps: $(WEB_RFP_LIB) $(WEB_LSP_LIB)

web: $(WEB_RFP_LIB) $(WEB_LSP_LIB) $(OBJ_DIR)/version.h
	$(MAKE) -f $(NGWEB)/ngweb.mk APPDIR=$(CURDIR) NAME=ngSid WEB_NATIVE=ngsid WEB_COUNT=1 WEB_MA=0 WEB_HVSC=1 WEB_HEADIMG=assets/c64-header.png WEB_HEADLINK=https://commodore.net/computer/ WEB_EXPORTS=_main,_ng_web_add,_ng_web_hvsc,_ng_web_size \
		HINT="Drop SID files here" \
		WEB_INC="-I. -Igui -Ilsp -Ibuild $(WEB_LSP_INC)" \
		WEB_EXTRA="-fexceptions -sDEFAULT_TO_CXX" WEB_LIBS="$(WEB_LSP_LIB) $(WEB_RFP_LIB)" SRC="$(WEB_SRC)"
	cp web/hvsc.php build/web/hvsc.php

clean:
	rm -rf $(OBJ_DIR) ngSid ngsid_test hvsc_test engine_test render_wav build-web

distclean: clean
	rm -rf third_party

.PHONY: all deps install check clean distclean web web-deps

# Windows cross build (make windows, make windows-zip)
include packaging/windows/windows.mk
