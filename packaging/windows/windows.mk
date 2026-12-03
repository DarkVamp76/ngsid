# ---- Windows (cross build with MinGW-w64): build/win/ngSid.exe + SDL2.dll -------------------------
#      Included by the Makefile. SDL2 for MinGW from github.com/libsdl-org/SDL releases (SDL2-devel-<v>-mingw.tar.gz),
#      unpacked to build/win-deps. libresidfp / libsidplayfp are built for Windows from the same verified tarballs
#      in third_party/win. Test: wine build/win/ngSid.exe
WIN_HOST = x86_64-w64-mingw32
# libresidfp needs std::thread: on Debian/Ubuntu use the -posix compilers (WIN_CC=...-gcc-posix WIN_CXX=...-g++-posix)
WIN_CC  ?= $(WIN_HOST)-gcc
WIN_CXX ?= $(WIN_HOST)-g++
WIN_SDL ?= $(firstword $(wildcard build/win-deps/SDL2-*/$(WIN_HOST)))
WIN_TP   = third_party/win
WIN_RFP_INST  = $(WIN_TP)/residfp
WIN_RFP_LIB   = $(WIN_RFP_INST)/lib/libresidfp.a
WIN_LSP_SRC   = $(WIN_TP)/libsidplayfp-$(LSP_VER)
WIN_LSP_BUILD = $(WIN_TP)/lsp-build
WIN_LSP_LIB   = $(WIN_LSP_BUILD)/src/.libs/libsidplayfp.a
WIN_LSP_INC   = -I$(WIN_RFP_INST)/include -I$(WIN_LSP_SRC)/src -I$(WIN_LSP_BUILD)/src -I$(WIN_LSP_BUILD) -I$(WIN_LSP_SRC)/src/sidplayfp \
                -I$(WIN_LSP_BUILD)/src/sidplayfp -I$(WIN_LSP_SRC)/src/builders/residfp-builder -I$(WIN_LSP_BUILD)/src/builders/residfp-builder/residfp \
                -I$(WIN_LSP_SRC)/src/builders/residfp-builder/residfp -DHAVE_CONFIG_H
WIN_OBJ  = build/win
WIN_COBJ = main hvsc gfx_gl win psid ngsid
WIN_XOBJ = engine ngsid-emu ngsid-builder

$(WIN_RFP_LIB): $(RFP_TAR)
	rm -rf third_party/win/libresidfp-$(RFP_VER) third_party/win/rfp-build third_party/win/residfp
	mkdir -p $(WIN_TP)/rfp-build
	tar -xzf $(RFP_TAR) -C $(WIN_TP)
	cd $(WIN_TP)/rfp-build && CC=$(WIN_CC) CXX=$(WIN_CXX) ../libresidfp-$(RFP_VER)/configure --host=$(WIN_HOST) --disable-shared --enable-static --prefix=$(abspath $(WIN_RFP_INST)) >/dev/null
	$(MAKE) -C $(WIN_TP)/rfp-build -j$$(nproc 2>/dev/null || echo 2) >/dev/null
	$(MAKE) -C $(WIN_TP)/rfp-build install >/dev/null

$(WIN_LSP_LIB): $(LSP_TAR) $(WIN_RFP_LIB)
	rm -rf third_party/win/libsidplayfp-$(LSP_VER) third_party/win/lsp-build
	mkdir -p $(WIN_LSP_BUILD)
	tar -xzf $(LSP_TAR) -C $(WIN_TP)
	cd $(WIN_LSP_BUILD) && PKG_CONFIG_LIBDIR=$(abspath $(WIN_RFP_INST))/lib/pkgconfig PKG_CONFIG_PATH= CC=$(WIN_CC) CXX=$(WIN_CXX) ../libsidplayfp-$(LSP_VER)/configure --host=$(WIN_HOST) \
		--disable-shared --enable-static --without-exsid --without-usbsid --disable-tests >/dev/null
	$(MAKE) -C $(WIN_LSP_BUILD) -j$$(nproc 2>/dev/null || echo 2) >/dev/null

$(WIN_OBJ)/ngsid-res.o: packaging/windows/ngsid.rc packaging/windows/ngsid.ico packaging/windows/ngsid.manifest
	@mkdir -p $(WIN_OBJ)
	$(WIN_HOST)-windres -I packaging/windows packaging/windows/ngsid.rc -O coff -o $@

$(WIN_OBJ)/ngSid.exe: gui/main.c gui/hvsc.c gui/gfx_gl.c gui/win.c psid.c ngsid.c lsp/engine.cpp lsp/ngsid-emu.cpp lsp/ngsid-builder.cpp \
                      $(wildcard gui/*.h gui/*.inc lsp/*.h *.h) $(OBJ_DIR)/version.h $(WIN_LSP_LIB) $(WIN_OBJ)/ngsid-res.o
	@test -n "$(WIN_SDL)" || { echo "SDL2 for MinGW missing: unpack SDL2-devel-<v>-mingw.tar.gz to build/win-deps"; exit 1; }
	@mkdir -p $(WIN_OBJ)
	for f in gui/main.c gui/hvsc.c gui/gfx_gl.c gui/win.c psid.c ngsid.c; do \
		$(WIN_CC) -std=c99 -O2 -I. -Igui -I$(OBJ_DIR) -I$(WIN_SDL)/include -c -o $(WIN_OBJ)/$$(basename $$f .c).o $$f || exit 1; done
	for f in $(WIN_XOBJ); do \
		$(WIN_CXX) -std=c++11 -O2 $(WIN_LSP_INC) -I. -Ilsp -c -o $(WIN_OBJ)/$$f.o lsp/$$f.cpp || exit 1; done
	$(WIN_CXX) -s -static-libstdc++ -static-libgcc -o $@ $(addprefix $(WIN_OBJ)/,$(addsuffix .o,$(WIN_COBJ) $(WIN_XOBJ)) ngsid-res.o) \
		$(WIN_LSP_LIB) $(WIN_RFP_LIB) -L$(WIN_SDL)/lib -lmingw32 -lSDL2main -lSDL2 -lwininet -lws2_32 -lm -mwindows \
		-Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic
	cp $(WIN_SDL)/bin/SDL2.dll $(WIN_OBJ)/

windows: $(WIN_OBJ)/ngSid.exe

# Windows ZIP: ngSid.exe, SDL2.dll, licences -> dist/ngSid-<version>-windows-x64.zip
windows-zip: $(WIN_OBJ)/ngSid.exe
	mkdir -p $(WIN_OBJ)/zip/ngSid dist
	cp $(WIN_OBJ)/ngSid.exe $(WIN_OBJ)/SDL2.dll $(WIN_OBJ)/zip/ngSid/
	cp LICENSE $(WIN_OBJ)/zip/ngSid/LICENSE.txt
	cp $(WIN_SDL)/../LICENSE.txt $(WIN_OBJ)/zip/ngSid/LICENSE-SDL2.txt
	cd $(WIN_OBJ)/zip && zip -qr9 -FS ../../../dist/ngSid-$(VERSION)-windows-x64.zip ngSid

.PHONY: windows windows-zip
