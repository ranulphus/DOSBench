# Build configuration; override in config.local.mk (not committed).
# DOSBench builds against a checkout of RetroGPU beside it: the Glide runtime
# (glide/), DOS-GL (gl/, libGL.a, its SDL3), the HAL, the test shim and the
# Loop A harness, on its main as it is (no pins). GLBENCH also needs the dgk
# kit's checkout (docs/glosbench.md).
RETROGPU     ?= $(HOME)/RetroGPU
# The game ports (Quake, Quake 2, Half-Life, PrBoom-plus, Duke, ClassiCube): DOS-Ports' checkout beside RetroGPU.
DOSPORTS     ?= $(HOME)/DOS-Ports
DGK          ?= $(HOME)/dgk
FIFTHWHEEL   ?= $(HOME)/FifthWheel
WATCOM       ?= $(HOME)/.local/opt/watcom-20260901
DJGPP_PREFIX ?= $(HOME)/.local/opt/djgpp-gcc1220
HOST_CC      ?= gcc
PYTHON       ?= python3
