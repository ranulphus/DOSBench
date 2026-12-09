# DOSBench: a Glide 2.x and OpenGL 1.1 benchmark for DOS (docs/).
#
#   make                  BENCHG.EXE (Glide), BENCHGL.EXE (OpenGL), DBMENU.EXE
#   make tests-host       host unit tests
#   make scene-stats      replay the scenes on the host: determinism, triangles, fill
#   make data             fetch and convert the scenes (tools/assets.py)
#   make loopa CARD=g450  run both programs in 86Box (tools/run.py)
#   make check-deps       RetroGPU's checkout is there (its main as it is)
include config.mk
-include config.local.mk

BUILD_ID := $(shell git describe --always --dirty 2>/dev/null || echo unknown)
Q ?= @
MGAHAL := $(RETROGPU)
DOSGL  := $(RETROGPU)/gl
# Dependency files from before RetroGPU (2026-11-08) name ~/MGA-Glide's and ~/DOSGL's trees, which are
# retired: they and their objects are dropped once, so the next build makes them afresh against RetroGPU.
$(foreach d,$(shell grep -rlE '/(MGA-Glide|DOSGL)/' build --include='*.d' 2>/dev/null),$(shell rm -f $(d) $(d:.d=.o) $(d:.d=.obj)))

CORE_SRCS := $(wildcard src/core/*.c)
.PHONY: all deps check-deps tests-host data loopa clean help scene-stats
all: build/dos/BENCHG.EXE build/dos/BENCHGL.EXE build/dos/DBMENU.EXE

# ---- RetroGPU's checkout -------------------------------------------------
# No pins (the owner's decision, 2026-11-02: before alpha everything is on main trunk).
check-deps:
	@for d in "RETROGPU $(RETROGPU)/hal/include/mga/hal.h" "RETROGPU $(DOSGL)/include/GL/gl.h"; do \
	  [ -f "$${d#* }" ] || { echo "check-deps: no $${d%% *} checkout ($${d#* } is missing)"; exit 1; }; \
	done
# The pieces DOSBench uses from it, built in place.
deps: check-deps
	$(Q)$(MAKE) -s -C $(RETROGPU) build/gen/stamp build/ow/mgahal_exe.lib runtime dostools
	$(Q)$(MAKE) -s -C $(DOSGL) lib

# ---- BENCHG.EXE: Open Watcom, DOS/4GW, Glide through MGA-Glide's loader (RetroGPU's tests/shim) --
OWBIN := $(WATCOM)/binl64
OWENV := env WATCOM=$(WATCOM) INCLUDE=$(WATCOM)/h PATH=$(OWBIN):$(PATH)
WCC   := $(OWENV) $(OWBIN)/wcc386
WLINK := $(OWENV) $(OWBIN)/wlink
OW_CFLAGS := -bt=dos -mf -3s -fp5 -fpi87 -zri -ei -j -zastd=c99 -zq -we -wx -oxt \
             -i=src/core -i=src/backend -i=$(RETROGPU)/glide/include -i=$(RETROGPU)/hal/include \
             -i=$(RETROGPU)/build/gen -i=$(RETROGPU)/tests/shim -i=build/gen -dMGA_OW=1 \
             -dDB_PROG="\"BENCHG\"" -dDB_BUILD_ID="\"$(BUILD_ID)\"" -dHX_BUILD_ID="\"$(BUILD_ID)\""
SHIM_SRCS := $(RETROGPU)/tests/shim/hx.c $(RETROGPU)/tests/shim/leload.c $(RETROGPU)/tests/shim/glbind.c \
             $(RETROGPU)/build/gen/glapi_names.c
G_OBJS := $(patsubst %.c,build/ow/%.obj,$(CORE_SRCS) src/backend/rb_glide.c src/backend/gtex.c) \
          $(patsubst $(RETROGPU)/%.c,build/ow/mga/%.obj,$(SHIM_SRCS))

build/ow/%.obj: %.c | deps
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC     $<"
	$(Q)$(WCC) $(OW_CFLAGS) -ad=$(@:.obj=.d) -adt=$@ -add=$< -adfs -fo=$@ $<
build/ow/mga/%.obj: $(RETROGPU)/%.c | deps
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC     $(notdir $<)"
	$(Q)$(WCC) $(OW_CFLAGS) -ad=$(@:.obj=.d) -adt=$@ -add=$< -adfs -fo=$@ $<
-include $(shell find build/ow -name '*.d' 2>/dev/null)

build/dos/BENCHG.EXE: $(G_OBJS) $(RETROGPU)/build/ow/mgahal_exe.lib
	@mkdir -p $(dir $@)
	$(Q)echo "  WLINK   $@"
	$(Q)$(WLINK) system dos4g option quiet option stack=128k name $@ $(addprefix file ,$(G_OBJS)) \
	  library $(RETROGPU)/build/ow/mgahal_exe.lib option map=$(@:.EXE=.map)

# ---- BENCHGL.EXE and DBMENU.EXE: DJGPP, CWSDPMI, DOS-GL's libGL.a ---------
DJENV := env LD_LIBRARY_PATH=$(DJGPP_PREFIX)/hostlib
DJCC  := $(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-gcc
DJ_CFLAGS := -std=gnu99 -O2 -march=i586 -Wall -Wextra -Werror -Isrc/core -Isrc/backend -Ibuild/gen \
             -I$(DOSGL)/include -I$(MGAHAL)/hal/include -I$(MGAHAL)/tests/shim -DMGA_DJGPP=1 \
             -DDB_BUILD_ID='"$(BUILD_ID)"' -DHX_BUILD_ID='"$(BUILD_ID)"'
L_OBJS := $(patsubst %.c,build/dj/%.o,$(CORE_SRCS) src/backend/rb_gl.c) build/dj/shim/hx.o

build/dj/%.o: %.c | deps
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) $(DJ_CFLAGS) -DDB_PROG='"BENCHGL"' -MMD -c -o $@ $<
build/dj/shim/hx.o: $(MGAHAL)/tests/shim/hx.c | deps
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    hx.c"
	$(Q)$(DJCC) $(DJ_CFLAGS) -MMD -c -o $@ $<
-include $(shell find build/dj -name '*.d' 2>/dev/null)

build/dos/BENCHGL.EXE: $(L_OBJS) $(DOSGL)/build/lib/libGL.a
	@mkdir -p $(dir $@)
	$(Q)echo "  DJLD    $@"
	$(Q)$(DJCC) -o $@ $(L_OBJS) $(DOSGL)/build/lib/libGL.a -lm
	@if [ -e "$(@:.EXE=.exe)" ] && ! [ "$(@:.EXE=.exe)" -ef "$@" ]; then rm -f "$(@:.EXE=.exe)"; fi

# The test registry (src/core/tests.json): one generated header for both
# programs and the menu, rewritten only when it changes.
build/gen/registry.h: tools/registry.py src/core/tests.json tools/games.json
	$(Q)$(PYTHON) tools/registry.py gen $@
$(G_OBJS) $(L_OBJS): | build/gen/registry.h

# The menu: no graphics, no shim; its test catalogue is the registry.
build/dos/DBMENU.EXE: src/menu/menu.c build/gen/registry.h src/core/version.h
	@mkdir -p $(dir $@)
	$(Q)echo "  DJLD    $@"
	$(Q)$(DJCC) -std=gnu99 -O2 -march=i386 -Wall -Wextra -Werror -Ibuild/gen -Isrc/core -o $@ $<
	@if [ -e "$(@:.EXE=.exe)" ] && ! [ "$(@:.EXE=.exe)" -ef "$@" ]; then rm -f "$(@:.EXE=.exe)"; fi

# ---- Host unit tests ------------------------------------------------------
HOST_CFLAGS := -std=gnu99 -O1 -g -Wall -Wextra -Werror -Isrc/core -Isrc/backend -Itests/host -Ibuild/gen \
               -I$(RETROGPU)/glide/include
UNIT_TESTS := stats vmath clip tex timer scene select score gs
UNIT_stats := src/core/stats.c
UNIT_vmath := src/core/vmath.c
UNIT_clip  := src/core/clip.c
UNIT_tex   := src/core/texutil.c src/backend/gtex.c
UNIT_timer := src/core/timer.c src/core/stats.c
UNIT_scene := src/core/scene.c src/core/vmath.c
UNIT_select := src/core/select.c src/core/registry.c
build/host/test_select: build/gen/registry.h
UNIT_score := src/core/score.c
UNIT_gs    := src/core/gs.c src/core/gsfx.c src/core/scene.c src/core/vmath.c src/core/cull.c src/core/dbutil.c src/core/lvworld.c src/core/bspvis.c \
              tests/host/rb_stub.c
build/host/test_gs: build/host/selftest2.dbs
.SECONDEXPANSION:
build/host/test_%: tests/unit/test_%.c tests/unit/unit.c tests/unit/unit.h $$(UNIT_$$*) $(wildcard src/core/*.h src/backend/*.h)
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) $(HOST_CFLAGS) -o $@ $< tests/unit/unit.c $(UNIT_$*) -lm
# Scene replay on the host (tests/host): every frame of a level, model or
# scene test through a stub backend: hashes, triangles, draw calls, fill.
REPLAY_SRCS := tests/host/screplay.c tests/host/rb_stub.c src/core/dbutil.c src/core/level.c src/core/model.c \
               src/core/scene.c src/core/vmath.c src/core/cull.c src/core/bspvis.c src/core/gs.c src/core/gsfx.c \
               src/core/scenes.c src/core/lvworld.c
build/host/screplay: $(REPLAY_SRCS) tests/host/rb_stub.h $(wildcard src/core/*.h src/backend/*.h) build/gen/registry.h
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) $(HOST_CFLAGS) -Itests/host -o $@ $(REPLAY_SRCS) -lm
scene-stats: build/host/screplay
	$(Q)$(PYTHON) tools/scene_stats.py

build/host/selftest2.dbs: tools/dbs.py
	@mkdir -p $(dir $@)
	$(Q)$(PYTHON) tools/dbs.py --selftest2 $@
build/host/selftest.dbs: tools/dbs.py
	@mkdir -p $(dir $@)
	$(Q)$(PYTHON) tools/dbs.py --selftest $@
tests-host: $(UNIT_TESTS:%=build/host/test_%) build/host/selftest.dbs build/host/selftest2.dbs build/host/screplay
	@set -e; for t in $(UNIT_TESTS:%=build/host/test_%); do echo "== $$t"; $$t; done
	@set -e; for o in fwd rev shuf; do build/host/screplay scene build/host/selftest2.dbs --data . --order $$o; done \
	  | awk '{ for (i = 1; i <= NF; i++) if ($$i ~ /^hash=/) h[$$i]++ } END { n = 0; for (k in h) n++; \
	          print "== scene replay: " (n == 1 ? "the same frames forward, reversed and shuffled" : "FRAMES DIFFER"); exit n != 1 }'
	$(Q)$(PYTHON) tools/registry.py check
	$(Q)$(PYTHON) tools/registry.py selftest
	$(Q)$(PYTHON) tools/report.py selftest
	$(Q)$(PYTHON) tools/session.py selftest

# ---- Content and runs -----------------------------------------------------
data:
	$(PYTHON) tools/assets.py fetch convert
CARD ?= g450
loopa: all
	$(PYTHON) tools/run.py loopa --card $(CARD)

clean:
	rm -rf build out

help:
	@sed -n '3,7p' Makefile
