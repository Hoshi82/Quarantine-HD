# Quarantine static recompilation build.
CC      = clang
OPT    ?= -O1
PYTHON ?= python3
VERSION := $(shell cat VERSION)

BUILD  ?= build
OUT    ?= quarantine

# SDL3: given on the command line (release scripts), else pkg-config (Linux, MSYS2), else Homebrew's prefix.
ifdef SDL_LIBS
else ifeq ($(shell pkg-config --exists sdl3 2>/dev/null && echo yes),yes)
SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
SDL_LIBS   := $(shell pkg-config --libs sdl3)
else
SDL_PREFIX ?= $(shell brew --prefix sdl3 2>/dev/null || echo /opt/homebrew/opt/sdl3)
SDL_CFLAGS := -I$(SDL_PREFIX)/include
SDL_LIBS   := -L$(SDL_PREFIX)/lib -lSDL3
endif

CFLAGS  = $(OPT) -g $(ARCH_FLAGS) -std=c11 -D_DEFAULT_SOURCE -D_GNU_SOURCE -D_DARWIN_C_SOURCE -DUSE_SDL -DQUAR_VERSION='"$(VERSION)"' -Wno-unused-label \
          -Wno-unused-variable -Wno-parentheses-equality -Wno-unused-value -fno-strict-aliasing -fwrapv \
          $(SDL_CFLAGS)
LDFLAGS += $(ARCH_FLAGS)
LDLIBS  = $(SDL_LIBS) -lm -lpthread $(EXTRA_LDLIBS)

GEN_SRC = $(wildcard gen/*/*.c)
RT_SRC  = runtime/rt_core.c runtime/rt_sys.c runtime/rt_cd.c runtime/rt_snd.c runtime/rt_pad.c runtime/rt_disc.c runtime/rt_config.c runtime/rt_launcher.c runtime/rt_filter.c runtime/rt_le.c runtime/compat.c runtime/main.c
OBJ     = $(patsubst %.c,$(BUILD)/%.o,$(GEN_SRC) $(RT_SRC))

$(OUT): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

$(BUILD)/%.o: %.c runtime/rt.h runtime/sys.h runtime/disc.h runtime/compat.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# One translation per supported disc: English (extracted/cd) and French (extracted/fr/cd). A version
# whose SKIPIT.EXE you don't have gets an empty stub, so that build simply refuses that disc.
EXE_en ?= extracted/cd/SKIPIT.EXE
EXE_fr ?= extracted/fr/cd/SKIPIT.EXE
gen: tools/recomp.py tools/le.py
	rm -rf gen
	for t in en fr; do \
	  if [ "$$t" = en ]; then exe="$(EXE_en)"; else exe="$(EXE_fr)"; fi; \
	  if [ -f "$$exe" ]; then $(PYTHON) -I tools/recomp.py "$$exe" gen/$$t || exit 1; \
	  else $(PYTHON) -I tools/recomp.py --stub gen/$$t $$t; fi; done

clean:
	rm -rf build quarantine
.PHONY: gen clean
