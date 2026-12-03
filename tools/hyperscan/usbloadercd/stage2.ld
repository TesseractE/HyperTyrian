/* Linker script for USBLoaderCD Stage 2 (runs in high SDRAM at 0xA0C01000
 * so it can load target HYPER.EXE cleanly into 0xA00901FC without overlap). */
OUTPUT_FORMAT("elf32-littlescore", "elf32-bigscore", "elf32-littlescore")
OUTPUT_ARCH(score)
ENTRY(_hardware_init)

SECTIONS
{
	. = 0xA0C01000;

	.hardware_init : { KEEP(*(.hardware_init)) } = 0
	.text : { *(.text .stub .text.* .gnu.linkonce.t.*) } = 0
	.rodata : { *(.rodata .rodata.* .gnu.linkonce.r.*) }
	. = ALIGN(4);
	.data : { *(.data .data.* .gnu.linkonce.d.*) }
	. = ALIGN(4);
	_gp = . + 0x4000;
	.sdata : { _sdata_start = .; *(.sdata .sdata.* .gnu.linkonce.s.*) }
	. = ALIGN(4);
	__bss_start = .;
	.sbss : { *(.sbss .sbss.* .scommon) }
	_gp = _sdata_start + 0x4000;
	.bss : { *(.bss .bss.* COMMON) . = ALIGN(4); }
	_bss_end__ = .;
	_end = .;
	_stack = 0xA0E80000;
}
