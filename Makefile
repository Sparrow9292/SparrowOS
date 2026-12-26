CC = gcc
LD = ld
OBJDUMP = objdump
OBJCOPY = objcopy
BUILD = build
FLAGS = -m64 -mno-red-zone -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fpie -fno-strict-aliasing -fno-builtin -mno-mmx -mno-sse -mno-sse2 -O2 -Wall -Wextra
ifeq ($(LAB),1)
FLAGS += -DSPARROW_SETTINGS_LAB
endif
OBJS = $(BUILD)/boot.o $(BUILD)/kernel.o $(BUILD)/entry.o $(BUILD)/memory.o $(BUILD)/exceptions.o $(BUILD)/isr.o $(BUILD)/paging.o $(BUILD)/gdt.o $(BUILD)/cpu_entry.o $(BUILD)/scheduler.o $(BUILD)/timer_entry.o $(BUILD)/user.o $(BUILD)/user_entry.o $(BUILD)/app.o $(BUILD)/app_catalog.o $(BUILD)/disk.o $(BUILD)/sata.o $(BUILD)/nvme.o $(BUILD)/pci.o $(BUILD)/fat.o $(BUILD)/usb.o $(BUILD)/usb_protocol.o $(BUILD)/ramformat.o $(BUILD)/settings.o $(BUILD)/archive.o $(BUILD)/service.o $(BUILD)/editor.o $(BUILD)/compiler.o
.PHONY: all clean
all: $(BUILD)/SparrowOS-0.20.img $(BUILD)/SparrowMedia-0.20.img $(BUILD)/SparrowNvme-0.20.img $(BUILD)/SparrowUsb-0.20.img
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: src/%.c src/boot.h src/font.h src/dot_font.h src/memory.h src/exceptions.h src/paging.h src/gdt.h src/scheduler.h src/user.h src/app.h src/disk.h src/fat.h src/pci.h src/usb.h src/ramformat.h src/settings.h src/archive.h src/service.h src/editor.h src/editor_font.h src/compiler.h | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/%.o: src/%.S | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
APP_FILES = $(addprefix $(BUILD)/,hello.spx calc.spx spin.spx fault.spx disk.spx nvme.spx usb.spx)
$(BUILD)/%.spx: apps/%.S tools/make_app.py | $(BUILD)
	$(CC) -m64 -c $< -o $(BUILD)/app-$*.o
	@if $(OBJDUMP) -r $(BUILD)/app-$*.o | grep -q R_X86_64_; then echo "SPX code must not contain relocations"; exit 1; fi
	$(OBJCOPY) -j .text -O binary $(BUILD)/app-$*.o $(BUILD)/app-$*.code
	$(OBJCOPY) -j .data -O binary $(BUILD)/app-$*.o $(BUILD)/app-$*.data
	python3 tools/make_app.py $(BUILD)/app-$*.code $(BUILD)/app-$*.data $@ --entry $(if $(filter hello,$*),2,0)
$(BUILD)/app_catalog.o: src/app_catalog.S $(APP_FILES) | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/BOOTX64.EFI: $(OBJS)
	@if $(OBJDUMP) -r $^ | grep -q GOTPCREL; then echo "Unsupported GOT-relative object relocation"; exit 1; fi
	$(LD) -mi386pep --subsystem 10 --entry efi_main --image-base 0x100000 --enable-reloc-section --no-insert-timestamp --strip-all -o $@ $^
$(BUILD)/SparrowOS-0.20.img: $(BUILD)/BOOTX64.EFI tools/make_disk.py $(APP_FILES)
	python3 tools/make_disk.py $< $@
$(BUILD)/SparrowMedia-0.20.img: $(BUILD)/BOOTX64.EFI tools/make_disk.py $(BUILD)/disk.spx
	python3 tools/make_disk.py $< $@ --media
$(BUILD)/SparrowNvme-0.20.img: $(BUILD)/BOOTX64.EFI tools/make_disk.py $(BUILD)/nvme.spx
	python3 tools/make_disk.py $< $@ --nvme
$(BUILD)/SparrowUsb-0.20.img: $(BUILD)/BOOTX64.EFI tools/make_disk.py $(BUILD)/usb.spx
	python3 tools/make_disk.py $< $@ --usb
clean:
	rm -f $(OBJS) $(APP_FILES) $(BUILD)/app-*.o $(BUILD)/app-*.code $(BUILD)/app-*.data $(BUILD)/BOOTX64.EFI $(BUILD)/SparrowOS-0.20.img $(BUILD)/SparrowMedia-0.20.img $(BUILD)/SparrowNvme-0.20.img $(BUILD)/SparrowUsb-0.20.img
