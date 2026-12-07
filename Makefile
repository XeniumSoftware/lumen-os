# Lumen OS build.   make 64 | make 32 | make both (default)   make run | make run32 | make clean
S2SECT := 8
KLBA   := $(shell echo $$((1 + $(S2SECT))))
ARCH   ?= 64
B      := build$(ARCH)

COMMON := -std=gnu11 -O2 -Wall -Wextra -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
          -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-tree-loop-distribute-patterns -Ikernel
ifeq ($(ARCH),32)
CFLAGS  := $(COMMON) -m32
LDFLAGS := -m elf_i386 -nostdlib -static -no-pie -z max-page-size=0x1000 -T kernel/kernel32.ld
ASMSRC  := kernel/entry32.S kernel/isr32.S
NASMDEF := -DARCH32
else
CFLAGS  := $(COMMON) -mcmodel=kernel -mno-red-zone
LDFLAGS := -m elf_x86_64 -nostdlib -static -no-pie -z max-page-size=0x1000 -T kernel/kernel.ld
ASMSRC  := kernel/entry.S kernel/isr.S
NASMDEF :=
endif

ONLY64 := vmm proc elf syscall tty
CSRC := $(wildcard kernel/*.c)
ifeq ($(ARCH),32)
CSRC := $(filter-out $(addprefix kernel/,$(addsuffix .c,$(ONLY64))),$(CSRC))
endif
OBJ  := $(patsubst kernel/%.c,$(B)/%.o,$(CSRC)) $(patsubst kernel/%.S,$(B)/%.o,$(ASMSRC))
# user programs (64-bit only): built as static ELF at USER_BASE and embedded into the kernel; vfs_init copies them to /bin
UPROGS := hello echo cat ls forktest crash spin ps free memtest sleep sh
UFLAGS := -std=gnu11 -O2 -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mcmodel=large -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
          -fno-tree-loop-distribute-patterns -nostdlib -static -Ikernel -Iuser -Wl,-N -Wl,-Ttext=0x8000400000 -Wl,--build-id=none -Wl,--no-warn-rwx-segments -s
UELF := $(patsubst %,build64/user/%.elf,$(UPROGS))
ifeq ($(ARCH),64)
OBJ += $(B)/userbin.o
endif
HDR  := $(wildcard kernel/*.h)

.PHONY: all both 32 64 run run32 clean
all: both
both: ; $(MAKE) ARCH=64 64bit.img && $(MAKE) ARCH=32 32bit.img
64: ; $(MAKE) ARCH=64 64bit.img
32: ; $(MAKE) ARCH=32 32bit.img

$(B):
	mkdir -p $@
build64/user/%.elf: user/%.c user/ulib.c user/ulib.h user/crt0.S kernel/abi.h
	mkdir -p build64/user && gcc $(UFLAGS) user/crt0.S user/ulib.c $< -o $@
build64/userbin.c: $(UELF) tools/embed.py
	mkdir -p build64 && python3 tools/embed.py $@ $(UELF)
build64/userbin.o: build64/userbin.c
	gcc $(CFLAGS) -c $< -o $@
kernel/icons_data.h: tools/gen_icons.py $(wildcard icons/*.png)
	python3 tools/gen_icons.py icons kernel/icons_data.h
$(B)/%.o: kernel/%.c $(HDR) kernel/icons_data.h | $(B)
	gcc $(CFLAGS) -c $< -o $@
$(B)/%.o: kernel/%.S | $(B)
	gcc $(CFLAGS) -c $< -o $@
$(B)/kernel.elf: $(OBJ) kernel/kernel.ld kernel/kernel32.ld
	ld $(LDFLAGS) $(OBJ) -o $@
$(B)/kernel.bin: $(B)/kernel.elf
	objcopy -O binary $< $@
$(B)/stage1.bin: boot/stage1.asm | $(B)
	nasm -f bin -DS2SECT=$(S2SECT) $< -o $@
$(B)/stage2.bin: boot/stage2.asm $(B)/kernel.bin
	nasm -f bin $(NASMDEF) -DS2SECT=$(S2SECT) -DKLBA=$(KLBA) -DKSECT=$$(( ($$(stat -c%s $(B)/kernel.bin)+511)/512 )) $< -o $@
$(ARCH)bit.img: $(B)/stage1.bin $(B)/stage2.bin $(B)/kernel.bin
	python3 tools/mkimage.py $(B)/stage1.bin $(B)/stage2.bin $(B)/kernel.bin $@ $(S2SECT)

run: ; $(MAKE) ARCH=64 64bit.img && qemu-system-x86_64 -drive format=raw,file=64bit.img -m 512M -vga std
run32: ; $(MAKE) ARCH=32 32bit.img && qemu-system-x86_64 -drive format=raw,file=32bit.img -m 512M -vga std
clean: ; rm -rf build32 build64 kernel/*.o *.bin *.elf *bit.img
