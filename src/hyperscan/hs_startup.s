.extern main
.section .hardware_init,"ax",@progbits

.global _hardware_init
.ent _hardware_init
_hardware_init:
	/* Set global pointer */
	la      r28, _gp

	/* Zero BSS segment */
	la      r8, __bss_start
	la      r9, _bss_end__
	ldi     r10, 0
clear_bss_loop:
	cmp!    r8, r9
	bge!    clear_bss_done
	sb      r10, [r8]+, 1
	j       clear_bss_loop
	nop
clear_bss_done:

	/* Switch data cache from write-back to write-through */
	mfcr    r5, cr4
	nop
	li      r7, 0x80
	andri   r6, r5, 0x80
	cmp.c   r7, r6
	bne     under_wt
	nop
under_wb:
	la      r7, tgl_wb
	cache   0x1f, [r7, 0]
	nop
	nop
	nop
tgl_wb:
	cache   0x1d, [r7, 0]
	nop
under_wt:
	/* Enable BIU write buffer */
	la      r4, biu_wben
biu_wben:
	cache   0x1b, [r4, 0]

	/* Configure SDRAM */
	la      r9, 0x88070060
	la      r10, 0x95404b04
	sw      r10, [r9, 0]

	/* Set stack pointer */
	la      r0, _stack

	/* Call main(0, NULL) */
	ldi     r4, 0
	ldi     r5, 0
	jl      main
	nop

loop_to_self:
	j       loop_to_self
	nop

.end _hardware_init
