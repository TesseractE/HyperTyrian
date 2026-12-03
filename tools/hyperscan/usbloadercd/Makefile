TOOLCHAIN := /home/antigravity/opt/score-elf/bin
CC        := $(TOOLCHAIN)/score-elf-gcc
OBJCOPY   := $(TOOLCHAIN)/score-elf-objcopy
OBJDUMP   := $(TOOLCHAIN)/score-elf-objdump
SDK       := /home/antigravity/hypertyrian/sdk/score-sdk
BUILD     := build

CFLAGS    := -std=gnu99 -Os -Dhyperscan -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I$(BUILD)

.PHONY: all clean

all: $(BUILD)/HYPER.EXE audit

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/startup.o: startup.s | $(BUILD)
	$(CC) -x assembler-with-cpp -c $< -o $@

$(BUILD)/ff.o: $(SDK)/src/hyperscan/fatfs/ff.c | $(BUILD)
	$(CC) -Os -Dhyperscan -ffunction-sections -fdata-sections -I$(SDK)/include -c $< -o $@

$(BUILD)/stage2.o: stage2.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/stage2.elf: $(BUILD)/startup.o $(BUILD)/stage2.o $(BUILD)/ff.o stage2.ld
	$(CC) -nostartfiles -Tstage2.ld -Wl,--gc-sections $(BUILD)/startup.o $(BUILD)/stage2.o $(BUILD)/ff.o -lc -lgcc -o $@

$(BUILD)/stage2.bin: $(BUILD)/stage2.elf
	$(OBJCOPY) -O binary --gap-fill 0 $< $@

$(BUILD)/stage2_payload.h: $(BUILD)/stage2.bin
	python3 -c 'import sys; d=open("$(BUILD)/stage2.bin","rb").read(); f=open("$@","w"); f.write("static const unsigned int stage2_bin_len = %d;\nstatic const unsigned char stage2_bin[] = {\n" % len(d)); [f.write(" " + ",".join(str(b) for b in d[i:i+16]) + ",\n") for i in range(0,len(d),16)]; f.write("};\n"); f.close()'

$(BUILD)/stage1.o: stage1.c $(BUILD)/stage2_payload.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/stage1.elf: $(BUILD)/startup.o $(BUILD)/stage1.o stage1.ld
	$(CC) -nostartfiles -Tstage1.ld -Wl,--gc-sections $(BUILD)/startup.o $(BUILD)/stage1.o -lgcc -o $@

$(BUILD)/HYPER.EXE: $(BUILD)/stage1.elf
	$(OBJCOPY) -O binary --gap-fill 0 $< $@
	@ls -lh $@

audit: $(BUILD)/stage1.elf $(BUILD)/stage2.elf
	@if $(OBJDUMP) -d $(BUILD)/stage1.elf | grep -E '\b(ror|rol|rori|roli)\b'; then exit 1; fi
	@if $(OBJDUMP) -d $(BUILD)/stage2.elf | grep -E '\b(ror|rol|rori|roli)\b'; then exit 1; fi
	@echo "PASS: Zero unemulated rotate opcodes in USBLoaderCD"

clean:
	rm -rf $(BUILD)
