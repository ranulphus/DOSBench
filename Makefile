# DOSBench: a Glide 2.x and OpenGL 1.1 benchmark for DOS (docs/).
#
#   make                  BENCHG.EXE (Glide), BENCHGL.EXE (OpenGL), DBMENU.EXE
#   make glbench          GLBENCH.EXE: DOS-GL's feature tiers on dgk (docs/glosbench.md), GTOWN.PAK and GCANY.PAK beside it
#   make glbench-host     build/host/glbench: the same on OSMesa, headless (RetroGPU's dev container)
#   make glbench-loopa CARD=g400   GLBENCH.EXE's tests in 86Box, a few frames each: out/loopa-glbench-CARD/
#   make tests-host       host unit tests, and glbench-test (glbench-host's records, determinism, tiers)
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
.PHONY: all deps check-deps tests-host data loopa clean help scene-stats glbench glbench-host glbench-test \
        glbench-loopa check-deps-glbench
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
               -I$(RETROGPU)/glide/include -Isrc/glbench
UNIT_TESTS := stats vmath clip tex timer scene select score gs glb
UNIT_stats := src/core/stats.c
UNIT_vmath := src/core/vmath.c
UNIT_clip  := src/core/clip.c
UNIT_tex   := src/core/texutil.c src/backend/gtex.c
UNIT_timer := src/core/timer.c src/core/stats.c
UNIT_scene := src/core/scene.c src/core/vmath.c
UNIT_select := src/core/select.c src/core/registry.c
build/host/test_select: build/gen/registry.h
UNIT_score := src/core/score.c
UNIT_glb   := src/glbench/rimg.c src/glbench/rmesh.c src/core/texutil.c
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
	$(Q)$(PYTHON) fleet/cards.py --check
	$(Q)$(MAKE) -s glbench-test

# ---- GLBENCH.EXE: DOS-GL's feature tiers on dgk (docs/glosbench.md) --------
# DJGPP with dgk (DGK), DOS-GL's SDL3 and libGL.a: RetroGPU's builds as they are (nothing is built there).
# glbench-host is the same program on dgk's headless platform (OSMesa), built and run in RetroGPU's dev
# container (tools/dev), which mounts dgk's checkout (MGA_EXTRA_DIR). The shared core: the timer, the
# statistics, the records, the score and the registry (build/gen/glbench/registry.h: GLBENCH's rows).
-include $(DGK)/dgk.mk
DEV := $(RETROGPU)/tools/dev
GB_SRCS := $(wildcard src/glbench/*.c)
GB_CORE := $(addprefix src/core/,timer.c stats.c results.c score.c registry.c select.c vmath.c texutil.c)
GB_CFLAGS := -std=gnu99 -Wall -Wextra -Werror -ffp-contract=off $(DGK_CFLAGS) -Isrc/glbench -Isrc/core \
             -Ibuild/gen/glbench -I$(DOSGL)/include -I$(MGAHAL)/hal/include -DDB_PROG='"GLBENCH"' \
             -DDB_BUILD_ID='"$(BUILD_ID)"'
GB_DJ_CFLAGS := $(GB_CFLAGS) -O2 -march=i586 -fexcess-precision=standard -I$(DOSGL)/build/sdl/dos/include \
                -I$(MGAHAL)/tests/shim -DMGA_DJGPP=1 -DHX_BUILD_ID='"$(BUILD_ID)"'
GB_HOST_CFLAGS := $(GB_CFLAGS) -O2 -g
GB_DJ_OBJS := $(patsubst %.c,build/gb/dj/%.o,$(GB_SRCS) $(GB_CORE)) \
              $(patsubst $(DGK)/src/%.c,build/gb/dj/dgk/%.o,$(DGK_SRCS) $(DGK_SDL)) build/gb/dj/shim/hx.o
GB_HOST_OBJS := $(patsubst %.c,build/gb/host/%.o,$(GB_SRCS) $(GB_CORE) src/glbench/host/serial.c) \
                $(patsubst $(DGK)/src/%.c,build/gb/host/dgk/%.o,$(DGK_SRCS) $(DGK_HEADLESS))

check-deps-glbench: check-deps
	@for f in "$(DGK)/dgk.mk" "$(DOSGL)/build/lib/libGL.a" "$(DOSGL)/build/sdl/dos/lib/libSDL3.a"; do \
	  [ -f "$$f" ] || { echo "check-deps: $$f is missing (dgk's checkout; DOS-GL's lib and SDL builds)"; exit 1; }; \
	done
build/gen/glbench/registry.h: tools/registry.py src/core/tests.json tools/games.json
	$(Q)$(PYTHON) tools/registry.py gen $@ --prog glbench
$(GB_DJ_OBJS) $(GB_HOST_OBJS): | build/gen/glbench/registry.h

build/gb/dj/dgk/%.o: $(DGK)/src/%.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    dgk/$*.c"
	$(Q)$(DJCC) $(GB_DJ_CFLAGS) -MMD -c -o $@ $<
build/gb/dj/shim/hx.o: $(MGAHAL)/tests/shim/hx.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    hx.c"
	$(Q)$(DJCC) $(GB_DJ_CFLAGS) -MMD -c -o $@ $<
build/gb/dj/%.o: %.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) $(GB_DJ_CFLAGS) -MMD -c -o $@ $<
build/dos/GLBENCH.EXE: $(GB_DJ_OBJS) $(DOSGL)/build/sdl/dos/lib/libSDL3.a $(DOSGL)/build/lib/libGL.a
	@mkdir -p $(dir $@)
	$(Q)echo "  DJLD    $@"
	$(Q)$(DJCC) -o $@ $(GB_DJ_OBJS) $(DOSGL)/build/sdl/dos/lib/libSDL3.a $(DOSGL)/build/lib/libGL.a -lm
	@if [ -e "$(@:.EXE=.exe)" ] && ! [ "$(@:.EXE=.exe)" -ef "$@" ]; then rm -f "$(@:.EXE=.exe)"; fi
glbench: check-deps-glbench
	$(Q)$(MAKE) -s build/dos/GLBENCH.EXE build/data/GTOWN.PAK build/data/GHARB.PAK build/data/GCANY.PAK

# GTOWN's content (src/glbench/gtown.h, tools/gen/): made, lit and packed on the host, deterministic; GTOWN.PAK
# goes beside GLBENCH.EXE (DGK_DATA_DIR off DOS).
TOWNGEN_SRCS := tools/gen/towngen.c tools/gen/gtmesh.c tools/gen/gtpaint.c tools/gen/gtbake.c tools/gen/gtland.c \
                tools/gen/gtmodel.c
build/tools/towngen: $(TOWNGEN_SRCS) tools/gen/gt.h src/glbench/gtown.h $(DGK)/tools/pakw.c $(DGK)/src/base.c
	@mkdir -p $(dir $@)
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -std=gnu99 -O2 -Wall -Wextra -Werror -ffp-contract=off -Isrc/glbench -Itools/gen \
	  -I$(DGK)/include -I$(DGK)/tools -o $@ $(TOWNGEN_SRCS) $(DGK)/tools/pakw.c $(DGK)/src/base.c -lm
build/data/GTOWN.PAK: build/tools/towngen
	@mkdir -p $(dir $@)
	$(Q)echo "  GEN     $@"
	$(Q)build/tools/towngen $@ > build/data/towngen.log
# GHARB's likewise (src/glbench/gharb.h, tools/gen/harbgen.c and hb*.c): GHARB.PAK beside GLBENCH.EXE.
HARBGEN_SRCS := tools/gen/harbgen.c tools/gen/hbmesh.c tools/gen/hbpaint.c tools/gen/hbdxt.c tools/gen/hbbake.c \
                tools/gen/hbmodel.c
build/tools/harbgen: $(HARBGEN_SRCS) tools/gen/hb.h src/glbench/gharb.h $(DGK)/tools/pakw.c $(DGK)/src/base.c
	@mkdir -p $(dir $@)
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -std=gnu99 -O2 -Wall -Wextra -Werror -ffp-contract=off -Isrc/glbench -Itools/gen \
	  -I$(DGK)/include -I$(DGK)/tools -o $@ $(HARBGEN_SRCS) $(DGK)/tools/pakw.c $(DGK)/src/base.c -lm
build/data/GHARB.PAK: build/tools/harbgen
	@mkdir -p $(dir $@)
	$(Q)echo "  GEN     $@"
	$(Q)build/tools/harbgen $@ > build/data/harbgen.log

# GCANY's content (src/glbench/gcany.h, tools/gen/canyongen.c): the same way; GCANY.PAK beside it. gcpath.c (the
# river and the flight) is built into both the generator and GLBENCH.
CANYONGEN_SRCS := tools/gen/canyongen.c tools/gen/cgterrain.c tools/gen/cgbake.c tools/gen/cgpaint.c \
                  tools/gen/cgmodel.c tools/gen/cgmesh.c src/glbench/gcpath.c
build/tools/canyongen: $(CANYONGEN_SRCS) tools/gen/cg.h src/glbench/gcany.h $(DGK)/tools/pakw.c $(DGK)/src/base.c
	@mkdir -p $(dir $@)
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -std=gnu99 -O2 -Wall -Wextra -Werror -ffp-contract=off -Isrc/glbench -Itools/gen \
	  -I$(DGK)/include -I$(DGK)/tools -o $@ $(CANYONGEN_SRCS) $(DGK)/tools/pakw.c $(DGK)/src/base.c -lm
build/data/GCANY.PAK: build/tools/canyongen
	@mkdir -p $(dir $@)
	$(Q)echo "  GEN     $@"
	$(Q)build/tools/canyongen $@ > build/data/canyongen.log

build/gb/host/dgk/%.o: $(DGK)/src/%.c
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) $(GB_HOST_CFLAGS) -MMD -c -o $@ $<
build/gb/host/%.o: %.c
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) $(GB_HOST_CFLAGS) -MMD -c -o $@ $<
build/host/glbench: $(GB_HOST_OBJS)
	@mkdir -p $(dir $@)
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -o $@ $(GB_HOST_OBJS) -lOSMesa -lm
glbench-host: check-deps-glbench build/gen/glbench/registry.h build/data/GTOWN.PAK build/data/GHARB.PAK build/data/GCANY.PAK
	$(Q)MGA_EXTRA_DIR=$(DGK) $(DEV) $(MAKE) -s IN_DEV=1 build/host/glbench
# The host test (tools/glbench_test.py): every GLBENCH test headless with -fixed and a few frames, twice, and
# once held to DX6: well-formed records, the same frame CRCs both times, the DX9 test skipped with why=.
glbench-test: glbench-host
	$(Q)MGA_EXTRA_DIR=$(DGK) $(DEV) $(PYTHON) tools/glbench_test.py
-include $(shell find build/gb -name '*.d' 2>/dev/null)

# One Loop A run of GLBENCH.EXE (RetroGPU's harness, in its dev container): every test, a few frames each (the
# tiers' runs and skips, not speed: 86Box's is no card's). GLBENCH_LOOPA names the run (out/loopa-NAME/);
# LOOPA_FLAGS adds run.py's own, last (so --idle and --timeout override these): DOS-GL's software renderer with
# --pre "SET DGL_DEVICE=mem" (best at --modes 320x240: a frame of 8 layers takes seconds there), 86Box's
# interpreter with --dynarec 0.
GLBENCH_ARGS ?= --tests all --frames 5 -fixed -test
GLBENCH_LOOPA ?= glbench-$(CARD)
LOOPA_FLAGS ?=
glbench-loopa: glbench
	$(Q)$(DEV) python3 $(RETROGPU)/tools/loopa/run.py --name $(GLBENCH_LOOPA) --card $(CARD) \
	  --exe build/dos/GLBENCH.EXE --file build/data/GTOWN.PAK --file build/data/GHARB.PAK --file build/data/GCANY.PAK --args="$(GLBENCH_ARGS)" \
	  --out $(CURDIR)/out/loopa-$(GLBENCH_LOOPA) \
	  --idle 300 --timeout 1500 $(LOOPA_FLAGS); cat out/loopa-$(GLBENCH_LOOPA)/status

# GFORS's content (src/glbench/gfors.h, tools/gen/forestgen.c and its fg*.c): made on the host, deterministic, as
# GTOWN.PAK is; GFORS.PAK goes beside GLBENCH.EXE (C:\TEST in Loop A), DGK_DATA_DIR off DOS.
FORESTGEN_SRCS := tools/gen/forestgen.c tools/gen/fgutil.c tools/gen/fgpaint.c tools/gen/fgmodel.c
build/tools/forestgen: $(FORESTGEN_SRCS) tools/gen/fg.h src/glbench/gfors.h $(DGK)/tools/pakw.c $(DGK)/src/base.c
	@mkdir -p $(dir $@)
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -std=gnu99 -O2 -Wall -Wextra -Werror -ffp-contract=off -Isrc/glbench -Itools/gen \
	  -I$(DGK)/include -I$(DGK)/tools -o $@ $(FORESTGEN_SRCS) $(DGK)/tools/pakw.c $(DGK)/src/base.c -lm
build/data/GFORS.PAK: build/tools/forestgen
	@mkdir -p $(dir $@)
	$(Q)echo "  GEN     $@"
	$(Q)build/tools/forestgen $@ > build/data/forestgen.log
glbench glbench-host: build/data/GFORS.PAK
glbench-loopa: override LOOPA_FLAGS += --file build/data/GFORS.PAK
# GFORS's programs against the cards' native limits, by DOS-GL's own compilers (tools/gen/gfprogcheck.c; opt in)
GFCHECK_SRCS := $(addprefix $(DOSGL)/src/gl/,vertex.c buffer.c matrix.c state.c raster.c light.c texgen.c clip.c \
                progff.c progparse.c texq.c fogcoord.c) $(addprefix $(MGAHAL)/hal/src/,pir/pir.c radeon/r300fp.c nvidia/nvfp.c nvidia/nv40vp.c \
                radeon/r500vs.c)
build/tools/gfprogcheck: tools/gen/gfprogcheck.c src/glbench/gfprog.c src/glbench/gfprog.h
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) -std=gnu11 -O1 -w -I$(DOSGL)/include -I$(MGAHAL)/hal/include -I$(DOSGL)/src/gl -Isrc/glbench \
	  -o $@ tools/gen/gfprogcheck.c src/glbench/gfprog.c $(GFCHECK_SRCS) -lm
gfors-progcheck: build/tools/gfprogcheck
	$(Q)build/tools/gfprogcheck
.PHONY: gfors-progcheck

# ---- Content and runs -----------------------------------------------------
data:
	$(PYTHON) tools/assets.py fetch convert
CARD ?= g450
loopa: all
	$(PYTHON) tools/run.py loopa --card $(CARD)

clean:
	rm -rf build out

help:
	@sed -n '3,11p' Makefile
