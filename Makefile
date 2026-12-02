# PowerTorrent — builds on Haiku/Renku, VitruvianOS (V\OS, a BeOS-like OS based on Linux)
# and Linux with Cosmoe (Hokku), from the same sources.
#
#   make          -> ./PowerTorrent
#   make test     -> host-side tests of src/core (any OS with libtorrent, no Haiku API)
#   make install  -> copies the app to your apps folder
#
# Contract the packaging scripts rely on:
#   - `make` leaves the binary at ./$(NAME) and the compiled resources at
#     obj/$(NAME).rsrc (V\OS, Haiku) or obj/$(NAME).rsrc.o (Cosmoe);
#   - CXXFLAGS/LDFLAGS from the command line ADD to ours (override +=);
#   - COSMOE_ROOT selects the Cosmoe install;
#   - HAIKU_CROSS=1 (with tools/haiku-arm64's env.sh sourced) cross-compiles for
#     Haiku arm64.

NAME     := PowerTorrent
RDEF     := res/PowerTorrent.rdef
CXX      ?= g++
CXXFLAGS ?= -O2 -g
override CXXFLAGS += -std=c++17 -Wall -Wno-multichar -Wno-deprecated-declarations
UNAME    := $(shell uname -s)
VOS_HEADERS ?= /system/develop/headers
COSMOE_ROOT ?= /usr
VOS_ARCH := $(if $(filter aarch64,$(shell uname -m)),arm64,$(shell uname -m))

CORE_SRCS := $(wildcard src/core/*.cpp)
SRCS     := $(wildcard src/app/*.cpp) $(CORE_SRCS)
INCLUDES := src/core src/app
RSRC_DEPS := res/icon.rdef res/toolbar.rdef $(wildcard data/nova3/*.py)

# libtorrent's own defines (TORRENT_ABI_VERSION...) must match how it was built, so
# take them from pkg-config; a static arm64 build passes LT_CFLAGS/LT_LIBS itself.
ifneq ($(HAIKU_CROSS),)
  # tools/haiku-arm64/build-deps.sh's static libtorrent, built with these defines
  LT_CFLAGS ?= -DTORRENT_ABI_VERSION=2 -DTORRENT_USE_OPENSSL -DTORRENT_USE_LIBCRYPTO \
	-DTORRENT_SSL_PEERS -DBOOST_ASIO_NO_DEPRECATED -DBOOST_SYSTEM_USE_UTF8 \
	-DBOOST_ASIO_ENABLE_CANCELIO -DTORRENT_USE_RTC=0
  LT_LIBS   ?= -ltorrent-rasterbar -lssl -lcrypto -l:libz.a
else
  LT_CFLAGS ?= $(shell pkg-config --cflags libtorrent-rasterbar 2>/dev/null)
  LT_LIBS   ?= $(or $(shell pkg-config --libs libtorrent-rasterbar 2>/dev/null),\
	-ltorrent-rasterbar -lssl -lcrypto)
endif
override CXXFLAGS += $(LT_CFLAGS)
# Hokku's Arch package ships a broken liblocalestub.a (slim LTO objects): there,
# pass the object of hokku/src/kits/locale/CatalogStub.cpp as LOCALESTUB.
LOCALESTUB ?= -llocalestub
APP_LIBS := $(LT_LIBS) $(LOCALESTUB)

# V\OS builds only: BColumnListView's private headers, which the link-time SDK leaves out
VOS_INCLUDES := src/vos

override CXXFLAGS += $(addprefix -I,$(INCLUDES))

ifneq ($(HAIKU_CROSS),)
  # Haiku arm64, cross-compiled on Linux: . <work>/env.sh from
  # tools/haiku-arm64/make-sysroot.sh, then make HAIKU_CROSS=1
  PLATFORM     := Haiku
  override CXXFLAGS += $(HAIKU_CROSS_CFLAGS) -I$(HAIKU_ARM64)/deps/include -D_DEFAULT_SOURCE \
                 -I$(HAIKU_ARM64_SYSROOT)/develop/headers/private/interface
  override LDFLAGS  += $(HAIKU_CROSS_LDFLAGS) -L$(HAIKU_ARM64)/deps/lib
  LIBS         := -lbe -ltracker -ltranslation -lnetwork -lcolumnlistview $(APP_LIBS)
  RESOURCES     = rc -o obj/$(NAME).rsrc $(RDEF) && xres -o $@ obj/$(NAME).rsrc
else ifeq ($(UNAME),Haiku)
  PLATFORM     := Haiku
  # Boost.Asio needs netdb.h's HOST_NOT_FOUND, NI_MAXHOST..., which Haiku keeps
  # behind _DEFAULT_SOURCE
  override CXXFLAGS += -I/boot/system/develop/headers/private/interface -D_DEFAULT_SOURCE
  LIBS         := -lbe -ltracker -ltranslation -lnetwork -lcolumnlistview $(APP_LIBS)
  INSTALL_DIR  := $(shell finddir B_USER_NONPACKAGED_DIRECTORY)/apps
  RESOURCES     = rc -o obj/$(NAME).rsrc $(RDEF) && xres -o $@ obj/$(NAME).rsrc
else
  ifeq ($(shell pkg-config --exists vos 2>/dev/null && echo yes),yes)
    # VitruvianOS with vos-dev (pkg-config), or a link-time SDK's env.sh
    PLATFORM    := VitruvianOS
    override CXXFLAGS += $(shell pkg-config --cflags vos) -fPIC -DAPP_VOS \
                   -I$(shell pkg-config --variable=includedir vos)/os/be_apps/Tracker \
                   $(addprefix -I,$(VOS_INCLUDES))
    LIBS        := $(shell pkg-config --libs vos) -ltracker -ltranslation $(APP_LIBS)
  else ifneq ($(wildcard $(VOS_HEADERS)/os/BeBuild.h),)
    # VitruvianOS 0.6.x: headers in the system package, no pkg-config
    PLATFORM    := VitruvianOS
    VOS_DIRS    := . os os/app os/drivers os/kernel os/support os/storage \
                   os/translation os/config os/add-ons/file_system \
                   os/add-ons/graphics os/add-ons/registrar \
                   os/add-ons/network_settings os/arch/$(VOS_ARCH) os/device \
                   os/drivers/bus os/game os/interface os/locale \
                   os/locale/tools os/mail os/net os/posix/compat/sys \
                   os/add-ons/input_server os/add-ons/tracker os/opengl \
                   os/media2 posix build build/config_headers config \
                   os/be_apps/Tracker
    override CXXFLAGS += $(addprefix -I$(VOS_HEADERS)/,$(VOS_DIRS)) \
                   -include LinuxBuildCompatibility.h -fPIC -DAPP_VOS \
                   $(addprefix -I,$(VOS_INCLUDES))
    LIBS        := -lbe -lroot -ltracker -ltranslation $(APP_LIBS)
  else ifneq ($(wildcard $(COSMOE_ROOT)/include/os/app/Application.h),)
    # Plain Linux with Cosmoe (the Haiku API as a library on X11/Wayland)
    PLATFORM    := Cosmoe
    COSMOE_DIRS := config os os/add-ons/graphics os/app os/game os/interface \
                   os/kernel os/locale \
                   os/media os/net os/storage os/support os/translation \
                   os/be_apps/Tracker private/interface private/shared \
                   private/support posix
    override CXXFLAGS += -I$(COSMOE_ROOT)/include \
                   $(addprefix -I$(COSMOE_ROOT)/include/,$(COSMOE_DIRS)) \
                   -DAPP_COSMOE -fPIC
    COSMOE_RPATH ?= $$ORIGIN/../lib
    LIBS        := -L$(COSMOE_ROOT)/lib -lbe -ltracker $(APP_LIBS) \
                   -Wl,-rpath,'$(COSMOE_RPATH)' -Wl,--export-dynamic
    INSTALL_DIR := $(HOME)/.local/bin
    EXTRA_OBJS  := obj/$(NAME).rsrc.o
    RESOURCES    = true
  else
    PLATFORM    := none
  endif
  ifeq ($(PLATFORM),VitruvianOS)
    INSTALL_DIR := $(or $(shell finddir B_USER_NONPACKAGED_DIRECTORY 2>/dev/null),$(HOME)/config/non-packaged)/apps
    RESOURCES    = rc -o $(CURDIR)/obj/$(NAME).rsrc $(CURDIR)/$(RDEF) \
                   && xres -o $(CURDIR)/$@ $(CURDIR)/obj/$(NAME).rsrc \
                   && resattr -O -o $(CURDIR)/$@ $(CURDIR)/obj/$(NAME).rsrc
  endif
endif

OBJS := $(patsubst %.cpp,obj/%.o,$(SRCS))

all: check-platform $(NAME)

check-platform:
ifeq ($(PLATFORM),none)
	@echo "$(NAME) needs Haiku, VitruvianOS, or Linux with Cosmoe."
	@echo "V\OS: pkg-config vos, or headers in $(VOS_HEADERS)."
	@echo "Linux: Cosmoe installed under COSMOE_ROOT=$(COSMOE_ROOT)."
	@false
endif

obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(OBJS:.o=.d)

obj/$(NAME).rsrc.o: $(RDEF) $(RSRC_DEPS)
	@mkdir -p obj
	LD_LIBRARY_PATH=$(COSMOE_ROOT)/lib $(COSMOE_ROOT)/bin/rc -o obj/$(NAME).rsrc $(RDEF)
	cd obj && ld -r -b binary $(NAME).rsrc -o $(NAME).rsrc.o
	objcopy --rename-section .data=.cosmoe_rsrc \
		--add-section .note.GNU-stack=/dev/null \
		--set-section-flags .note.GNU-stack=noload,readonly obj/$(NAME).rsrc.o

$(NAME): $(OBJS) $(EXTRA_OBJS) $(RDEF) $(RSRC_DEPS)
	@mkdir -p obj
	$(CXX) $(LDFLAGS) $(OBJS) $(EXTRA_OBJS) -o $@ $(LIBS)
	$(RESOURCES)
	@if command -v mimeset >/dev/null 2>&1; then mimeset -f $@; fi

deb: all
	sh packaging/build-deb.sh

hpkg:
	sh packaging/build-hpkg.sh

# Host-side tests: src/core only, with the host's compiler and libtorrent.
HOST_LT := $(shell pkg-config --cflags --libs libtorrent-rasterbar 2>/dev/null)
obj/core_test: tests/core_test.cpp $(CORE_SRCS) $(wildcard src/core/*.h)
	@mkdir -p obj
	g++ -std=c++17 -O1 -g -Wall -Wno-deprecated-declarations -Isrc/core \
		$(if $(filter Haiku,$(UNAME)),-D_DEFAULT_SOURCE) \
		tests/core_test.cpp $(CORE_SRCS) -o $@ $(HOST_LT) -lpthread

test: obj/core_test
	./obj/core_test

install: all
	mkdir -p "$(INSTALL_DIR)"
	cp $(NAME) "$(INSTALL_DIR)/"
	@if command -v mimeset >/dev/null 2>&1; then mimeset -f "$(INSTALL_DIR)/$(NAME)"; fi

clean:
	rm -rf obj $(NAME)

.PHONY: all check-platform test install clean deb hpkg
