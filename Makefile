# ==========================================================
# 🧱 Glyphborn Master Makefile
# Comprehensive cross-platform build system
# ----------------------------------------------------------
# Targets:
#   🐧 Linux  (native GCC)
#   🪟 Windows x86 / x64 (MinGW cross-compile)
#
# Supported Distros:
#   - Vanilla  (standalone)
#   - Steam    (Steamworks SDK)
#   - GOG      (future integration)
#
# Features:
#   ✅ Multi-platform / multi-distro matrix
#   ✅ Version/revision embedding via compiler flags
#   ✅ Source-hash-based skip system (no unnecessary rebuilds)
#   ✅ Revision increments only when source changed
#   🧼 Stripping + SHA256 checksums
#   🧠 WSL / MSYS environment protection
#   🐞 Debug + Verbose toggles
# ==========================================================


# ==========================================================
# 🎨 Colors
# ==========================================================
GREEN  := \033[1;32m
BLUE   := \033[1;34m
YELLOW := \033[1;33m
RED    := \033[1;31m
GRAY   := \033[0;37m
BOLD   := \033[1m
RESET  := \033[0m

.DEFAULT_GOAL := all

# ==========================================================
# 🧠 Environment Sanity Check
# ==========================================================
ifeq ($(OS),Windows_NT)
  UNAME_S := $(shell uname -s 2>/dev/null)
  ifneq (,$(findstring MINGW,$(UNAME_S)))
  else ifneq (,$(findstring MSYS,$(UNAME_S)))
  else ifneq (,$(findstring Linux,$(UNAME_S)))
  else
    $(error ❌ ${RED}ERROR:${RESET} Run under WSL, MSYS2, or Linux — not CMD/PowerShell.)
  endif
endif


# Skip versioning for non-build targets
ifeq ($(MAKECMDGOALS),clean)
    SKIP_VERSIONING := true
endif
ifeq ($(MAKECMDGOALS),distclean)
    SKIP_VERSIONING := true
endif
ifeq ($(MAKECMDGOALS),buildver)
    SKIP_VERSIONING := true
endif

ifeq ($(SKIP_VERSIONING),)
FORCE ?= false
VERSION_META := $(shell tools/build/version.sh $(FORCE))

ifeq ($(VERSION_META),SKIP)
$(info 🔁 No changes detected — skipping build)
SKIP_BUILD := true
else
include $(VERSION_META)

# Now that FULL_VERSION exists, define build paths
BUILD_BASE := build/$(FULL_VERSION)
BUILD_TIME := $(shell date +"%Y-%m-%d %H:%M:%S")
endif
endif

# ==========================================================
# 🔧 Compiler Version Flags
# ==========================================================
CFLAGS_VERSION = \
    -DGB_VERSION=\"$(VERSION)\" \
    -DGB_REVISION=\"$(BUILD_REV)\" \
    -DGB_FULL_VERSION=\"$(FULL_VERSION)\"


# ==========================================================
# 🎯 Build Targets / Toolchains
# ==========================================================
DISTROS := Vanilla Steam GOG

CC_LINUX  = /usr/bin/gcc
CC_WIN64  = /usr/bin/x86_64-w64-mingw32-gcc
CC_WIN32  = /usr/bin/i686-w64-mingw32-gcc
CC_YGG     = $(HOME)/buildroot/output/host/bin/aarch64-linux-gcc
# LD_YGG    = /usr/bin/aarch64-linux-gnu-ld

STRIP_LINUX = /usr/bin/strip
STRIP_WIN64 = /usr/bin/x86_64-w64-mingw32-strip
STRIP_WIN32 = /usr/bin/i686-w64-mingw32-strip
STRIP_YGG   = $(HOME)/buildroot/output/host/bin/aarch64-linux-strip

# ==========================================================
# 📂 Windows Resources
# ==========================================================
WINDRES_WIN32 = /usr/bin/i686-w64-mingw32-windres
WINDRES_WIN64 = /usr/bin/x86_64-w64-mingw32-windres

# ==========================================================
# ⚙️ Verbose / Debug Mode
# ==========================================================
VERBOSE ?= true
DEBUG   ?= false

ifneq (,$(filter $(VERBOSE),true))
  WARNFLAGS := -Wall -Wextra
  VERBOSE_MSG := echo "🔍 ${BLUE}Verbose mode enabled (showing compiler warnings)${RESET}"
else
  WARNFLAGS :=
  VERBOSE_MSG := echo "🤫 ${GRAY}Verbose mode disabled (quiet build)${RESET}"
endif

ifneq (,$(filter $(DEBUG),true))
  CFLAGS_DEBUG := -g -DDEBUG
  SUBSYSTEM := console
  DEBUG_MSG := echo "🐞 ${YELLOW}Debug mode enabled (symbols + console window)${RESET}"
else
  CFLAGS_DEBUG :=
  CFLAGS_BASE += -O2
  SUBSYSTEM := windows
  DEBUG_MSG := echo "🚀 ${GREEN}Release mode (optimized)${RESET}"
endif


# ==========================================================
# 🔧 Base Compiler / Linker Flags
# ==========================================================
XENOSCRIPT_DIR := externals/xenoscript
XENOSCRIPT_VM_LINUX := $(XENOSCRIPT_DIR)/bin/libxenovm.a
XENOSCRIPT_VM_WIN32 := $(XENOSCRIPT_DIR)/bin/libxenovm-win32.a
XENOSCRIPT_VM_WIN64 := $(XENOSCRIPT_DIR)/bin/libxenovm-win64.a
XENOSCRIPT_TOOLS_LINUX := $(addprefix $(XENOSCRIPT_DIR)/bin/,xenoc xar xenolsp)
XENOSCRIPT_TOOLS_WIN32 := $(addprefix $(XENOSCRIPT_DIR)/bin/,xenoc32.exe xar32.exe xenolsp32.exe)
XENOSCRIPT_TOOLS_WIN64 := $(addprefix $(XENOSCRIPT_DIR)/bin/,xenoc.exe xar.exe xenolsp.exe)

CFLAGS_BASE += -std=c17 $(WARNFLAGS) -Iincludes -Iresources -I$(XENOSCRIPT_DIR)/includes -I$(XENOSCRIPT_DIR)/source/stdlib -MMD -MP

CFLAGS_LIN  = $(CFLAGS_BASE) -I/c/linux/include
LDFLAGS_LIN = -L/c/linux/lib -lGL -lX11 -lXext -lXrandr -lXrender -lasound -lm
LDFLAGS_WIN = -luser32 -lopengl32 -lgdi32 -ldsound -lkernel32 -lwinmm -lxinput -lm

# Yggdrasil compiler flags - bare metal, no stdlib, links against SDK
CFLAGS_YGG = \
    $(CFLAGS_BASE) \
    -D__YGGDRASIL__ \
    -DDISTRO_YGGDRASIL

LDFLAGS_YGG = -lm -lpthread

# ==========================================================
# 🎮 Steamworks SDK
# ==========================================================
STEAM_SDK_PATH        := externals/steamworks
STEAM_SDK_INCLUDE     := $(STEAM_SDK_PATH)/public
STEAM_SDK_LIB_LINUX   := $(STEAM_SDK_PATH)/redistributable_bin/linux64
STEAM_SDK_LIB_WIN64   := $(STEAM_SDK_PATH)/redistributable_bin/win64
STEAM_SDK_LIB_WIN32   := $(STEAM_SDK_PATH)/redistributable_bin


# ==========================================================
# 🎮 Yggdrasil SDK
# ==========================================================
YGG_SDK_PATH		  := externals/yggdrasil
YGG_SDK_INCLUDE		  := $(YGG_SDK_PATH)/include

# ==========================================================
# 📷 Icon
# ==========================================================
ICON_SRC = resources/glyphborn.png
ICON_ICO = resources/glyphborn.ico
ICON_HEADER := includes/generated/Icon.h

$(ICON_ICO): $(ICON_SRC)
	@echo "🎨 ${BLUE}Generating Windows icon from $(ICON_SRC)...${RESET}"
	@convert $< -define icon:auto-resize=256,128,64,48,32,16 $@

$(ICON_HEADER): $(ICON_SRC)
	@echo "🖼  ${BLUE}Generating icon header...${RESET}"
	@python3 tools/build/gen_icon.py $< $@

# ==========================================================
# 🧩 Per-Distro Flag Injection
# ==========================================================
define set_distro_flags
  ifeq ($1,Steam)
    CFLAGS_DISTRO = -DDISTRO_STEAM -I$(STEAM_SDK_INCLUDE)
    ifeq ($2,Linux)
      LDFLAGS_DISTRO = -L$(STEAM_SDK_LIB_LINUX) -lsteam_api
    else ifeq ($2,Win64)
      LDFLAGS_DISTRO = -L$(STEAM_SDK_LIB_WIN64) -lsteam_api64
    else ifeq ($2,Win32)
      LDFLAGS_DISTRO = -L$(STEAM_SDK_LIB_WIN32) -lsteam_api
    endif
  else ifeq ($1,GOG)
    CFLAGS_DISTRO = -DDISTRO_GOG -Iexternals/gog
    LDFLAGS_DISTRO =
  else
    CFLAGS_DISTRO = -DDISTRO_VANILLA
    LDFLAGS_DISTRO =
  endif
endef


# ==========================================================
# 🧠 World Data Code Generation
# ==========================================================

GENERATED_SOURCE 	:= source/generated
GENERATED_HEADERS 	:= includes/generated

GENERATED_FILES     := \
	$(GENERATED_HEADERS)/Audio.h \
    $(GENERATED_SOURCE)/Geometry.c \
    $(GENERATED_HEADERS)/Geometry.h \
    $(GENERATED_SOURCE)/Collision.c \
    $(GENERATED_HEADERS)/Collision.h \
    $(GENERATED_SOURCE)/Tileset_Regional.c \
    $(GENERATED_HEADERS)/Tileset_Regional.h \
    $(GENERATED_SOURCE)/Tileset_Local.c \
    $(GENERATED_HEADERS)/Tileset_Local.h \
    $(GENERATED_SOURCE)/Tileset_Interior.c \
    $(GENERATED_HEADERS)/Tileset_Interior.h \
    $(GENERATED_SOURCE)/World_Headers.c \
    $(GENERATED_HEADERS)/World_Headers.h \
    $(GENERATED_SOURCE)/World_Matrix.c \
    $(GENERATED_HEADERS)/World_Matrix.h \
	$(GENERATED_SOURCE)/Skeletons.c \
    $(GENERATED_HEADERS)/Skeletons.h \
    $(GENERATED_SOURCE)/Meshs.c \
    $(GENERATED_HEADERS)/Meshs.h \
    $(GENERATED_SOURCE)/Animations.c \
    $(GENERATED_HEADERS)/Animations.h \
    $(GENERATED_SOURCE)/Materials.c \
    $(GENERATED_HEADERS)/Materials.h \
    $(GENERATED_SOURCE)/DialogueTable.c \
    $(GENERATED_HEADERS)/DialogueTable.h \
    $(GENERATED_SOURCE)/Locales.c \
    $(GENERATED_HEADERS)/Locales.h \
	$(GENERATED_HEADERS)/LocaleBindings.h \
    $(GENERATED_HEADERS)/LocaleIndex.h
	
REGISTRY_JSON := $(shell find data/registry -name '*.json')


# ==========================================================
# 📁 Source Discovery
# ==========================================================
SRC_ALL			:= $(shell find source -name '*.c')
SRC_ALL			:= $(filter-out source/scripting/glyphborn_host_declare.c,$(SRC_ALL))
SRC_LINUX		:= $(filter-out %_windows.c %_yggdrasil.c, $(SRC_ALL))
SRC_WINDOWS		:= $(filter-out %_linux.c %_yggdrasil.c, $(SRC_ALL))

# REPLACE WITH ACTUAL SOURCES LATER
# SRC_YGGDRASIL   := $(filter-out %_linux.c %_windows.c, $(SRC_ALL))

SRC_YGGDRASIL := $(SRC_LINUX)

OBJDIR_LINUX 	:= obj/linux
OBJDIR_WIN32 	:= obj/win32
OBJDIR_WIN64 	:= obj/win64
OBJDIR_YGG      := obj/yggdrasil

OBJ_LINUX		:= $(patsubst source/%.c,	$(OBJDIR_LINUX)/%.o,	$(SRC_LINUX))
OBJ_WIN32		:= $(patsubst source/%.c,	$(OBJDIR_WIN32)/%.o,	$(SRC_WINDOWS))
OBJ_WIN64		:= $(patsubst source/%.c,	$(OBJDIR_WIN64)/%.o,	$(SRC_WINDOWS))
OBJ_YGG			:= $(patsubst source/%.c,	$(OBJDIR_YGG)/%.o,		$(SRC_YGGDRASIL))

DEP_LINUX 		:= $(OBJ_LINUX:.o=.d)
DEP_WIN32 		:= $(OBJ_WIN32:.o=.d)
DEP_WIN64 		:= $(OBJ_WIN64:.o=.d)
DEP_YGG			:= $(OBJ_YGG:.o=.d)

# ==========================================================
# 📁 Data Discovery
# ==========================================================

DATA_SKIN   := $(shell find data -name '*.gbskin')
DATA_MAPS   := $(shell find data -name '*.mtx' -o -name '*.hdr')
DATA_ALL    := $(DATA_SKIN) $(DATA_MAPS)

OBJ_DATA_LINUX	:= $(patsubst data/%, obj/data/linux/%.o, 		$(DATA_ALL))
OBJ_DATA_WIN32	:= $(patsubst data/%, obj/data/win32/%.o, 		$(DATA_ALL))
OBJ_DATA_WIN64	:= $(patsubst data/%, obj/data/win64/%.o, 		$(DATA_ALL))
OBJ_DATA_YGG    := $(patsubst data/%, obj/data/yggdrasil/%.o, 	$(DATA_ALL))

OBJ_RC_WIN32 := obj/win32/glyphborn.res.o
OBJ_RC_WIN64 := obj/win64/glyphborn.res.o

# ==========================================================
# 🌍 Full Target Matrix
# ==========================================================
YGG_TARGET := $(BUILD_BASE)/Vanilla/yggdrasil/glyphborn_yggdrasil

ALL_TARGETS := $(foreach D,$(DISTROS), \
    $(BUILD_BASE)/$(D)/linux/glyphborn_linux \
    $(BUILD_BASE)/$(D)/win32/glyphborn_win32.exe \
    $(BUILD_BASE)/$(D)/win64/glyphborn_win64.exe)

# ==========================================================
# 🏗 Default Rule
# ==========================================================
.PHONY: all banner checksums clean distclean buildver postbuild yggdrasil

ifeq ($(SKIP_BUILD),true)

all: banner
	@echo ""
	@echo "────────────────────────────────────────────"
	@echo "🔁 No changes detected — skipping build"
	@echo "────────────────────────────────────────────"

else

all: banner
	@$(VERBOSE_MSG)
	@$(DEBUG_MSG)
	@$(MAKE) $(ALL_TARGETS)
	@$(MAKE) --no-print-directory checksums
	@$(MAKE) --no-print-directory postbuild
	@echo ""
	@echo "────────────────────────────────────────────"
	@echo "✅ ${GREEN}All builds complete for Glyphborn $(FULL_VERSION)${RESET}"
	@echo "   🐧  Linux / 🪟  Win32 / 🪟  Win64"
	@echo "   ⚙️  Yggdrasil is temporarily available via its explicit target only."
	@echo "📦 Output: ${BLUE}$(BUILD_BASE)${RESET}"
	@echo "────────────────────────────────────────────"

endif

yggdrasil: $(YGG_TARGET)

# ==========================================================
# 🎬 Build Banner
# ==========================================================
banner:
	@echo ""
	@echo "${BOLD}===========================================${RESET}"
	@echo "🚀 ${BLUE}Building Glyphborn v$(FULL_VERSION)${RESET}"
	@echo "🕒 Build Time: ${YELLOW}$(BUILD_TIME)${RESET}"
	@echo "${BOLD}===========================================${RESET}"
	@echo ""

# ==========================================================
# 🐧 Linux Build
# ==========================================================
$(BUILD_BASE)/%/linux/glyphborn_linux: $(OBJ_LINUX) $(OBJ_DATA_LINUX) $(XENOSCRIPT_VM_LINUX) $(XENOSCRIPT_TOOLS_LINUX)
	@echo "🟩 ${GREEN}[Linux/$*] Linking...${RESET}"
	@mkdir -p $(dir $@)
	$(eval $(call set_distro_flags,$*,Linux))
	$(CC_LINUX) $(CFLAGS_LIN) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) $(CFLAGS_DISTRO) \
		$(OBJ_LINUX) $(OBJ_DATA_LINUX) $(XENOSCRIPT_VM_LINUX) -o $@ $(LDFLAGS_LIN) $(LDFLAGS_DISTRO)
	$(STRIP_LINUX) --strip-unneeded $@
	@mkdir -p $(dir $@)/data
	@cp -r data/volumes/* $(dir $@)/data
	@mkdir -p $(dir $@)/tools
	@cp $(XENOSCRIPT_TOOLS_LINUX) $(dir $@)/tools/
	@cp $(ICON_SRC) $(dir $@)glyphborn.png
	@printf '[Desktop Entry]\nName=Glyphborn\nExec=%sglyphborn_linux\nIcon=%sglyphborn.png\nType=Application\nCategories=Game;\nTerminal=false\nComment=Glyphborn %s\n' \
		$(CURDIR)/$(dir $@) $(CURDIR)/$(dir $@) $(FULL_VERSION) \
		> $(dir $@)Glyphborn.desktop
	@chmod +x $(dir $@)Glyphborn.desktop
	@echo "   ${GREEN}✔ Built → $@${RESET}"


# ==========================================================
# 🪟 Win32 Build
# ==========================================================
$(BUILD_BASE)/%/win32/glyphborn_win32.exe: $(OBJ_WIN32)  $(OBJ_DATA_WIN32) $(OBJ_RC_WIN32) $(XENOSCRIPT_VM_WIN32) $(XENOSCRIPT_TOOLS_WIN32)
	@echo "🟨 ${YELLOW}[Win32/$*] Linking...${RESET}"
	@mkdir -p $(dir $@)
	$(eval $(call set_distro_flags,$*,Win32))
	$(CC_WIN32) $(CFLAGS_BASE) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) $(CFLAGS_DISTRO) \
		-D_WIN32 -Wl,-subsystem,$(SUBSYSTEM) \
		$(OBJ_WIN32) $(OBJ_DATA_WIN32) $(OBJ_RC_WIN32) $(XENOSCRIPT_VM_WIN32) -o $@ $(LDFLAGS_WIN) $(LDFLAGS_DISTRO)
	$(STRIP_WIN32) --strip-unneeded $@
	@mkdir -p $(dir $@)/data
	@cp -r data/volumes/* $(dir $@)/data
	@mkdir -p $(dir $@)/tools
	@cp $(XENOSCRIPT_TOOLS_WIN32) $(dir $@)/tools
	@echo "   ${GREEN}✔ Built → $@${RESET}"


# ==========================================================
# 🪟 Win64 Build
# ==========================================================
$(BUILD_BASE)/%/win64/glyphborn_win64.exe: $(OBJ_WIN64) $(OBJ_DATA_WIN64) $(OBJ_RC_WIN64) $(XENOSCRIPT_VM_WIN64) $(XENOSCRIPT_TOOLS_WIN64)
	@echo "🟦 ${BLUE}[Win64/$*] Linking...${RESET}"
	@mkdir -p $(dir $@)
	$(eval $(call set_distro_flags,$*,Win64))
	$(CC_WIN64) $(CFLAGS_BASE) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) $(CFLAGS_DISTRO) \
		-D_WIN64 -Wl,-subsystem,$(SUBSYSTEM) \
		$(OBJ_WIN64) $(OBJ_DATA_WIN64) $(OBJ_RC_WIN64) $(XENOSCRIPT_VM_WIN64) -o $@ $(LDFLAGS_WIN) $(LDFLAGS_DISTRO)
	$(STRIP_WIN64) --strip-unneeded $@
	@mkdir -p $(dir $@)/data
	@cp -r data/volumes/* $(dir $@)/data
	@mkdir -p $(dir $@)/tools
	@cp $(XENOSCRIPT_TOOLS_WIN64) $(dir $@)/tools/
	@echo "   ${GREEN}✔ Built → $@${RESET}"


# ==========================================================
# ⚙️  Yggdrasil Build (Vanilla Target)
# ==========================================================
$(YGG_TARGET): $(OBJ_YGG) $(OBJ_DATA_YGG)
	@echo "⚙️  ${BLUE}[Yggdrasil/Vanilla] Linking...${RESET}"
	@mkdir -p $(dir $@)
	$(CC_YGG) $(CFLAGS_YGG) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) \
		$(OBJ_YGG) $(OBJ_DATA_YGG) -o $@ $(LDFLAGS_YGG)
	$(STRIP_YGG) --strip-unneeded $@
	@echo "   ${GREEN}✔ Built → $@${RESET}"


# ==========================================================
# 🧠 World Data Code Generation
# ==========================================================
PACKABLE_DATA := $(shell find data -path data/volumes -prune -o \( \
    -name '*.bin' -o -name '*.gbaud' -o -name '*.mtx' -o -name '*.hdr' \
    -o -name '*.gbani' -o -name '*.gbsk' -o -name '*.gbmsh' -o -name '*.gbmat' \
    -o -name '*.locale' \) -print)
ASSET_MAP_JSON  := data/volumes/asset_map.json

# Track C/H + stdlib .xeno (and embed inputs) so edits invalidate the libs/tools.
XENOSCRIPT_SRCS := $(shell find $(XENOSCRIPT_DIR)/source $(XENOSCRIPT_DIR)/includes \
	$(XENOSCRIPT_DIR)/stdlib -type f \( \
		-name '*.c' -o -name '*.h' -o -name '*.xeno' \
	\) 2>/dev/null)

XENOSCRIPT_STAMP := $(XENOSCRIPT_DIR)/bin/.glyphborn_xenoscript_stamp

.PHONY: xenoscript-build
xenoscript-build: $(XENOSCRIPT_STAMP)

$(XENOSCRIPT_STAMP): $(XENOSCRIPT_SRCS)
	@echo "📜 ${BLUE}Building XenoScript (sources changed)...${RESET}"
	$(MAKE) -C $(XENOSCRIPT_DIR) stdlib
	$(MAKE) -C $(XENOSCRIPT_DIR) bin/xenoc bin/xar bin/xenolsp \
		bin/xenoc32.exe bin/xar32.exe bin/xenolsp32.exe \
		bin/xenoc.exe bin/xar.exe bin/xenolsp.exe \
		bin/libxenovm.a bin/libxenovm-win32.a bin/libxenovm-win64.a
	@mkdir -p $(dir $@)
	@touch $@

$(XENOSCRIPT_VM_LINUX) $(XENOSCRIPT_VM_WIN32) $(XENOSCRIPT_VM_WIN64): $(XENOSCRIPT_STAMP)
	@test -f $@

$(XENOSCRIPT_TOOLS_LINUX) $(XENOSCRIPT_TOOLS_WIN32) $(XENOSCRIPT_TOOLS_WIN64): $(XENOSCRIPT_STAMP)
	@test -f $@

$(ASSET_MAP_JSON): tools/build/pack_assets.py $(PACKABLE_DATA)
	@echo "🗜  Packing asset volumes..."
	@python3 tools/build/pack_assets.py

$(GENERATED_FILES) &: tools/build/embed_data.py $(ASSET_MAP_JSON) $(REGISTRY_JSON)
	@echo "🧠 Generating world data C files..."
	@python3 tools/build/embed_data.py

# ==========================================================
# 🧱 Compilation Rules
# ==========================================================
$(OBJDIR_LINUX)/%.o: source/%.c $(filter %.h, $(GENERATED_FILES)) $(ICON_HEADER)
	@mkdir -p $(dir $@)
	@printf "🔧 ${GRAY}Compiling (Linux): %s${RESET}\n" $<
	@$(CC_LINUX) $(CFLAGS_LIN) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) -c $< -o $@

$(OBJDIR_WIN32)/%.o: source/%.c $(filter %.h, $(GENERATED_FILES))
	@mkdir -p $(dir $@)
	@printf "🔧 ${GRAY}Compiling (Win32): %s${RESET}\n" $<
	@$(CC_WIN32) $(CFLAGS_BASE) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) -D_WIN32 -c $< -o $@

$(OBJDIR_WIN64)/%.o: source/%.c $(filter %.h, $(GENERATED_FILES))
	@mkdir -p $(dir $@)
	@printf "🔧 ${GRAY}Compiling (Win64): %s${RESET}\n" $<
	@$(CC_WIN64) $(CFLAGS_BASE) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) -D_WIN32 -D_WIN64 -c $< -o $@

$(OBJDIR_YGG)/%.o: source/%.c $(ASSET_MAP_JSON) $(OBJ_DATA_YGG) $(GENERATED_FILES)
	@mkdir -p $(dir $@)
	@printf "⚙️  ${GRAY}Compiling (Yggdrasil): %s${RESET}\n" $<
	@$(CC_YGG) $(CFLAGS_YGG) $(CFLAGS_DEBUG) $(CFLAGS_VERSION) -c $< -o $@

obj/data/linux/%.o: data/%
	@mkdir -p $(dir $@)
	@printf "📦 ${GRAY}Embedding binary: %s${RESET}\n" $<
	@ld -r -b binary $< -o $@

obj/data/win32/%.o: data/%
	@mkdir -p $(dir $@)
	@printf "📦 Embedding binary (Win32): %s\n" $<
	@i686-w64-mingw32-ld -r -b binary $< -o $@

obj/data/win64/%.o: data/%
	@mkdir -p $(dir $@)
	@printf "📦 Embedding binary (Win64): %s\n" $<
	@x86_64-w64-mingw32-ld -r -b binary $< -o $@

obj/data/yggdrasil/%.o: data/%
	@mkdir -p $(dir $@)
	@printf "📦 ${GRAY}Embedding binary (Yggdrasil): %s${RESET}\n" $<
	@aarch64-linux-gnu-ld -r -b binary $< -o $@

$(OBJ_RC_WIN32): resources/glyphborn.rc $(ICON_ICO)
	@mkdir -p $(dir $@)
	@printf "🎨 ${GRAY}Compiling resource (Win32): $<${RESET}\n"
	@$(WINDRES_WIN32) $< -o $@

$(OBJ_RC_WIN64): resources/glyphborn.rc $(ICON_ICO)
	@mkdir -p $(dir $@)
	@printf "🎨 ${GRAY}Compiling resource (Win64): $<${RESET}\n"
	@$(WINDRES_WIN64) $< -o $@

# ==========================================================
# 🔒 SHA256 Checksums
# ==========================================================
checksums:
	@echo "🔑 ${BLUE}Generating SHA256 checksums for $(BUILD_BASE)${RESET}"
	@mkdir -p $(BUILD_BASE)
	@find $(BUILD_BASE) -type f ! -name "checksums.txt" -print0 | xargs -0 -r sha256sum > $(BUILD_BASE)/checksums.txt
	@echo "📄 ${YELLOW}Checksums saved to: $(BUILD_BASE)/checksums.txt${RESET}"


# ==========================================================
# 🧹 Cleaning
# ==========================================================
clean:
	rm -rf obj
	@echo "🧽 ${YELLOW}Cleaned all object files.${RESET}"

distclean: clean
	rm -rf build
	@echo "🧽 ${YELLOW}Removed metadata and all builds.${RESET}"


# ==========================================================
# ℹ️ Build Version Info
# ==========================================================
buildver:
	@echo ""
	@echo "────────────────────────────────────────────"
	@echo "📦 ${BLUE}Glyphborn Build Version Info${RESET}"
	@echo "────────────────────────────────────────────"
	@tools/build/printver.sh
	@echo "────────────────────────────────────────────"
	@echo ""


postbuild:
	@echo "$(VERSION)" > tools/build/state/last_version
	@echo "$(CURRENT_HASH)" > tools/build/state/last_source_hash
	@echo "$(REVISION)" > tools/build/state/build_revision


# ==========================================================
# 📎 Include Dependency Files
# ==========================================================
-include $(DEP_LINUX) $(DEP_WIN32) $(DEP_WIN64) $(DEP_YGG)