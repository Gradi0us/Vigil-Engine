# make            bản chạy trên máy này
# make arm64      bản ARM64 Linux (aarch64-linux-gnu-gcc)
# make guest      các EXE thử (x86_64-w64-mingw32-gcc)
# make test       chạy mọi phép thử, trên cả hai bản nếu có qemu-aarch64
OUT    ?= build
CC     ?= gcc
ARMCC  ?= aarch64-linux-gnu-gcc
WCC    ?= x86_64-w64-mingw32-gcc
WCXX   ?= $(shell command -v x86_64-w64-mingw32-g++-posix || echo x86_64-w64-mingw32-g++)
FLAGS   = -std=gnu11 -O2 -g -Wall -Wextra -I../core -MMD -MP
SRC     = main run pe decode interp x87 jit nt_core nt_crt nt_crt_stdio nt_thread nt_seh nt_shared nt_user nt_gdi nt_gui screen \
          nt_proc nt_com nt_net nt_snd snd nt_vk
X64     = $(SRC:%=$(OUT)/x64/%.o) $(OUT)/x64/nhip.o
ARM     = $(SRC:%=$(OUT)/arm64/%.o) $(OUT)/arm64/nhip.o
GUEST   = hello crt files sys threads seh gui khoi cpu

all: $(OUT)/vigil-run
arm64: $(OUT)/vigil-run-arm64
guest: $(GUEST:%=$(OUT)/guest/%.exe)

$(OUT)/vigil-run: $(X64)
	$(CC) -o $@ $^ -lm -lpthread -ldl
$(OUT)/vigil-run-arm64: $(ARM)
	$(ARMCC) -o $@ $^ -lm -lpthread -ldl
$(OUT)/x64/%.o: %.c | $(OUT)/x64
	$(CC) $(FLAGS) -c $< -o $@
$(OUT)/arm64/%.o: %.c | $(OUT)/arm64
	$(ARMCC) $(FLAGS) -c $< -o $@
$(OUT)/x64/nhip.o: ../core/nhip.c | $(OUT)/x64
	$(CC) $(FLAGS) -c $< -o $@
$(OUT)/arm64/nhip.o: ../core/nhip.c | $(OUT)/arm64
	$(ARMCC) $(FLAGS) -c $< -o $@

LIBS_sys     = -lole32 -lshell32 -lshlwapi -lpsapi -luuid
LIBS_threads = -lsynchronization
LIBS_gui     = -mwindows -lgdi32 -luser32 -lwinmm
LIBS_khoi    = -mwindows -lgdi32 -luser32 -lwinmm
$(OUT)/guest/%.exe: guest/%.c | $(OUT)/guest
	$(WCC) -O2 -static -s -o $@ $< $(LIBS_$*)
$(OUT)/guest/%.exe: guest/%.cpp | $(OUT)/guest
	$(WCXX) -O2 -static -s -o $@ $< $(LIBS_$*)
$(OUT)/x64 $(OUT)/arm64 $(OUT)/guest:
	mkdir -p $@

test: all arm64 guest
	sh tests/run.sh

clean:
	rm -rf ./build
.PHONY: all arm64 guest test clean
-include $(wildcard $(OUT)/x64/*.d $(OUT)/arm64/*.d)
