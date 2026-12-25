CC = gcc
LD = ld
OBJDUMP = objdump
BUILD = build
FLAGS = -m64 -mno-red-zone -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fpie -fno-strict-aliasing -fno-builtin -mno-mmx -mno-sse -mno-sse2 -O2 -Wall -Wextra
OBJS = $(BUILD)/boot.o $(BUILD)/kernel.o $(BUILD)/entry.o $(BUILD)/memory.o $(BUILD)/exceptions.o $(BUILD)/isr.o $(BUILD)/paging.o $(BUILD)/gdt.o $(BUILD)/cpu_entry.o $(BUILD)/scheduler.o $(BUILD)/timer_entry.o $(BUILD)/user.o $(BUILD)/user_entry.o
.PHONY: all clean
all: $(BUILD)/SparrowOS-0.6.img
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: src/%.c src/boot.h src/font.h src/memory.h src/exceptions.h src/paging.h src/gdt.h src/scheduler.h src/user.h | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/%.o: src/%.S | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/BOOTX64.EFI: $(OBJS)
	@if $(OBJDUMP) -r $^ | grep -q GOTPCREL; then echo "Unsupported GOT-relative object relocation"; exit 1; fi
	$(LD) -mi386pep --subsystem 10 --entry efi_main --image-base 0x100000 --enable-reloc-section --no-insert-timestamp --strip-all -o $@ $^
$(BUILD)/SparrowOS-0.6.img: $(BUILD)/BOOTX64.EFI tools/make_disk.py
	python3 tools/make_disk.py $< $@
clean:
	rm -f $(OBJS) $(BUILD)/BOOTX64.EFI $(BUILD)/SparrowOS-0.6.img
