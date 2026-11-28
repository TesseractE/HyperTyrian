/* Linker script for HyperTyrian (Mattel HyperScan / SPG290 / S+Core 7 LE) */
OUTPUT_FORMAT("elf32-littlescore", "elf32-bigscore", "elf32-littlescore")
OUTPUT_ARCH(score)
ENTRY(_hardware_init)

SECTIONS
{
	.exception 0xA00901FC :
	{
		KEEP(*(.exception_vec))
	} = 0

	.stack 0xA0FFFFF0 :
	{
		_stack = .;
		*(.stack)
	}

	. = 0xA0091000;

	.hardware_init :
	{
		KEEP(*(.hardware_init))
	} = 0

	.init :
	{
		KEEP(*(.init))
	} = 0

	.text :
	{
		*(.text .stub .text.* .gnu.linkonce.t.*)
		*(.gnu.warning)
	} = 0

	.fini :
	{
		KEEP(*(.fini))
	} = 0

	PROVIDE(__etext = .);
	PROVIDE(_etext = .);
	PROVIDE(etext = .);

	.rodata :
	{
		*(.rodata .rodata.* .gnu.linkonce.r.*)
	}
	.rodata1 : { *(.rodata1) }
	.sdata2  : { *(.sdata2 .sdata2.* .gnu.linkonce.s2.*) }
	.sbss2   : { *(.sbss2 .sbss2.* .gnu.linkonce.sb2.*) }
	.eh_frame_hdr : { *(.eh_frame_hdr) }

	. = ALIGN(256) + (. & 255);
	. = ALIGN(4);

	PROVIDE(__preinit_array_start = .);
	.preinit_array : { *(.preinit_array) }
	PROVIDE(__preinit_array_end = .);

	PROVIDE(__init_array_start = .);
	.init_array : { *(.init_array) }
	PROVIDE(__init_array_end = .);

	PROVIDE(__fini_array_start = .);
	.fini_array : { *(.fini_array) }
	PROVIDE(__fini_array_end = .);

	.data :
	{
		__data_start = .;
		*(.data .data.* .gnu.linkonce.d.*)
		SORT(CONSTRUCTORS)
	}
	.data1 : { *(.data1) }
	.eh_frame : { KEEP(*(.eh_frame)) }
	.gcc_except_table : { *(.gcc_except_table) }

	.ctors :
	{
		KEEP(*crtbegin.o(.ctors))
		KEEP(*(EXCLUDE_FILE(*crtend.o) .ctors))
		KEEP(*(SORT(.ctors.*)))
		KEEP(*(.ctors))
	}
	.dtors :
	{
		KEEP(*crtbegin.o(.dtors))
		KEEP(*(EXCLUDE_FILE(*crtend.o) .dtors))
		KEEP(*(SORT(.dtors.*)))
		KEEP(*(.dtors))
	}
	.jcr : { KEEP(*(.jcr)) }
	.got : { *(.got.plt) *(.got) }

	_gp = . + 0x4000;
	.sdata :
	{
		_sdata_start = .;
		*(.sdata .sdata.* .gnu.linkonce.s.*)
	}
	_edata = .;
	PROVIDE(edata = .);

	. = ALIGN(4);
	__bss_start = .;
	__bss_start__ = .;
	.sbss :
	{
		PROVIDE(__sbss_start = .);
		PROVIDE(___sbss_start = .);
		*(.dynsbss)
		*(.sbss .sbss.* .gnu.linkonce.sb.*)
		*(.scommon)
		PROVIDE(__sbss_end = .);
		PROVIDE(___sbss_end = .);
	}
	_gp = _sdata_start + 0x4000;

	.bss :
	{
		*(.dynbss)
		*(.bss .bss.* .gnu.linkonce.b.*)
		*(COMMON)
		. = ALIGN(4);
	}
	. = ALIGN(4);
	_end = .;
	_bss_end__ = .;
	__bss_end__ = .;
	__end__ = .;
	PROVIDE(end = .);
}
