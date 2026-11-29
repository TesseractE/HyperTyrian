.org 0
.section .exception_vec,"ax"

.align 2
debug_vec:
	j       fault_service

.align 2
general_vec:
	j       fault_service

.align 2
.global int1_vec
int1_vec:  j fault_service
.align 2
int2_vec:  j fault_service
.align 2
int3_vec:  j fault_service
.align 2
int4_vec:  j fault_service
.align 2
int5_vec:  j fault_service
.align 2
int6_vec:  j fault_service
.align 2
int7_vec:  j fault_service
.align 2
int8_vec:  j fault_service
.align 2
int9_vec:  j fault_service
.align 2
int10_vec: j fault_service
.align 2
int11_vec: j fault_service
.align 2
int12_vec: j fault_service
.align 2
int13_vec: j fault_service
.align 2
int14_vec: j fault_service
.align 2
int15_vec: j fault_service
.align 2
int16_vec: j fault_service
.align 2
int17_vec: j fault_service
.align 2
int18_vec: j fault_service
.align 2
int19_vec: j fault_service
.align 2
int20_vec: j fault_service
.align 2
int21_vec: j fault_service
.align 2
int22_vec: j fault_service
.align 2
int23_vec: j fault_service
.align 2
.global hs_save_reg_vec_insn
hs_save_reg_vec_insn:
int24_vec: j save_reg
.align 2
int25_vec: j save_reg
.align 2
int26_vec: j save_reg
.align 2
int27_vec: j save_reg
.align 2
int28_vec: j save_reg
.align 2
int29_vec: j save_reg
.align 2
int30_vec: j save_reg
.align 2
int31_vec: j save_reg
.align 2
int32_vec: j save_reg
.align 2
int33_vec: j save_reg
.align 2
int34_vec: j save_reg
.align 2
int35_vec: j save_reg
.align 2
int36_vec: j save_reg
.align 2
int37_vec: j save_reg
.align 2
int38_vec: j save_reg
.align 2
int39_vec: j save_reg
.align 2
int40_vec: j save_reg
.align 2
int41_vec: j save_reg
.align 2
int42_vec: j save_reg
.align 2
int43_vec: j save_reg
.align 2
int44_vec: j save_reg
.align 2
int45_vec: j save_reg
.align 2
int46_vec: j save_reg
.align 2
int47_vec: j save_reg
.align 2
int48_vec: j save_reg
.align 2
int49_vec: j save_reg
.align 2
int50_vec: j save_reg
.align 2
int51_vec: j save_reg
.align 2
int52_vec: j save_reg
.align 2
int53_vec: j save_reg
.align 2
int54_vec: j save_reg
.align 2
int55_vec: j save_reg
.align 2
.global hs_timer5_vec_insn
hs_timer5_vec_insn:
int56_vec: j timer5_chain_vec
.align 2
int57_vec: j save_reg
.align 2
int58_vec: j save_reg
.align 2
int59_vec: j save_reg
.align 2
int60_vec: j save_reg
.align 2
int61_vec: j save_reg
.align 2
int62_vec: j save_reg
.align 2
int63_vec: j save_reg

.extern hs_fault_handler
.extern hs_irq_dispatch
.extern hs_timer_ticks_raw

fault_service:
	la      r28, _gp
	mfcr    r4, cr2
	mfcr    r5, cr5
	jl      hs_fault_handler
	nop
fault_hang:
	j       fault_hang
	nop

/*
 * Fast Timer 5 ISR with transparent chaining to the HyperScan BIOS INT_TIMER
 * handler (Timers 0..4, used by real-hardware BIOS CDServo / USB drivers).
 * Preserves ALL registers (including r28 / BIOS _gp and cr1 flags).
 */
.align 2
timer5_chain_vec:
	addi    r0, -16
	sw      r8,  [r0, 0x00]
	sw      r9,  [r0, 0x04]
	sw      r10, [r0, 0x08]
	mfcr    r8,  cr1
	sw      r8,  [r0, 0x0c]

	/* Check Timer 5 INT_FLAG (bit 26 = 0x04000000) */
	la      r8,  0x88165000
	lw      r9,  [r8, 0]
	la      r10, 0x04000000
	and     r9,  r9, r10
	cmpi.c  r9,  0
	beq     t5_check_bios
	nop

	/* Acknowledge Timer 5 (keep CTRL_EN | INT_EN | INT_FLAG = 0x8C000000) */
	la      r9,  0x8C000000
	sw      r9,  [r8, 0]

	/* Increment hs_timer_ticks_raw using absolute address (safe with BIOS r28) */
	la      r8,  hs_timer_ticks_raw
	lw      r9,  [r8, 0]
	addi    r9,  1
	sw      r9,  [r8, 0]

t5_check_bios:
	/* Check if any BIOS timer (Timers 0..4) has INT_FLAG (0x04000000) pending */
	la      r8,  0x88160000
	lw      r9,  [r8, 0]
	la      r8,  0x88161000
	lw      r10, [r8, 0]
	or      r9,  r9, r10
	la      r8,  0x88162000
	lw      r10, [r8, 0]
	or      r9,  r9, r10
	la      r8,  0x88163000
	lw      r10, [r8, 0]
	or      r9,  r9, r10
	la      r8,  0x88164000
	lw      r10, [r8, 0]
	or      r9,  r9, r10
	la      r10, 0x04000000
	and     r9,  r9, r10
	cmpi.c  r9,  0
	bne     t5_chain_bios
	nop

	/* Only Timer 5 fired: restore regs and return directly */
	lw      r8,  [r0, 0x0c]
	mtcr    r8,  cr1
	lw      r8,  [r0, 0x00]
	lw      r9,  [r0, 0x04]
	lw      r10, [r0, 0x08]
	addi    r0,  16
	nop
	nop
	rte
	nop
	nop
	nop
	nop

t5_chain_bios:
	/* BIOS Timer 0..4 pending: restore ALL regs and jump to original BIOS vec 56 */
	lw      r8,  [r0, 0x0c]
	mtcr    r8,  cr1
	lw      r8,  [r0, 0x00]
	lw      r9,  [r0, 0x04]
	lw      r10, [r0, 0x08]
	addi    r0,  16
	nop
	nop
.align 2
.global hs_bios_timer_chain_insn
hs_bios_timer_chain_insn:
	rte
	nop
	nop
	nop
	nop

.set r1
save_reg:
	addi    r0, -0xa4
	sw      r1,  [r0, 0x04]
	sw      r2,  [r0, 0x08]
	sw      r3,  [r0, 0x0c]
	sw      r4,  [r0, 0x10]
	sw      r5,  [r0, 0x14]
	sw      r6,  [r0, 0x18]
	sw      r7,  [r0, 0x1c]
	sw      r8,  [r0, 0x20]
	sw      r9,  [r0, 0x24]
	sw      r10, [r0, 0x28]
	sw      r11, [r0, 0x2c]
	sw      r12, [r0, 0x30]
	sw      r13, [r0, 0x34]
	sw      r14, [r0, 0x38]
	sw      r15, [r0, 0x3c]
	sw      r16, [r0, 0x40]
	sw      r17, [r0, 0x44]
	sw      r18, [r0, 0x48]
	sw      r19, [r0, 0x4c]
	sw      r20, [r0, 0x50]
	sw      r21, [r0, 0x54]
	sw      r22, [r0, 0x58]
	sw      r23, [r0, 0x5c]
	sw      r24, [r0, 0x60]
	sw      r25, [r0, 0x64]
	sw      r26, [r0, 0x68]
	sw      r27, [r0, 0x6c]
	sw      r28, [r0, 0x70]
	sw      r29, [r0, 0x74]
	sw      r30, [r0, 0x78]
	sw      r31, [r0, 0x7c]
	mfcr    r13, cr1
	sw      r13, [r0, 0x84]
	mfcr    r15, cr5
	sw      r15, [r0, 0x8c]
	mfcr    r16, cr0
	sw      r16, [r0, 0x80]
	mfceh   r13
	sw      r13, [r0, 0x90]
	mfcel   r13
	sw      r13, [r0, 0x94]
	mfsr    r13, sr0
	sw      r13, [r0, 0x98]
	mfsr    r13, sr1
	sw      r13, [r0, 0x9c]
	mfsr    r13, sr2
	sw      r13, [r0, 0xa0]
	la      r28, _gp
	mfcr    r4, cr2
	jl      hs_irq_dispatch
	lw      r8,  [r0, 0x90]
	mtceh   r8
	lw      r8,  [r0, 0x94]
	mtcel   r8
	lw      r8,  [r0, 0x98]
	mtsr    r8, sr0
	lw      r8,  [r0, 0x9c]
	mtsr    r8, sr1
	lw      r8,  [r0, 0xa0]
	mtsr    r8, sr2
	lw      r1,  [r0, 0x04]
	lw      r2,  [r0, 0x08]
	lw      r3,  [r0, 0x0c]
	lw      r4,  [r0, 0x10]
	lw      r5,  [r0, 0x14]
	lw      r6,  [r0, 0x18]
	lw      r7,  [r0, 0x1c]
	lw      r10, [r0, 0x28]
	lw      r11, [r0, 0x2c]
	lw      r12, [r0, 0x30]
	lw      r13, [r0, 0x34]
	lw      r14, [r0, 0x38]
	lw      r15, [r0, 0x3c]
	lw      r16, [r0, 0x40]
	lw      r17, [r0, 0x44]
	lw      r18, [r0, 0x48]
	lw      r19, [r0, 0x4c]
	lw      r20, [r0, 0x50]
	lw      r21, [r0, 0x54]
	lw      r22, [r0, 0x58]
	lw      r23, [r0, 0x5c]
	lw      r24, [r0, 0x60]
	lw      r25, [r0, 0x64]
	lw      r26, [r0, 0x68]
	lw      r27, [r0, 0x6c]
	lw      r28, [r0, 0x70]
	lw      r29, [r0, 0x74]
	lw      r30, [r0, 0x78]
	lw      r31, [r0, 0x7c]
	lw      r8,  [r0, 0x84]
	mtcr    r8, cr1
	lw      r8,  [r0, 0x8c]
	mtcr    r8, cr5
	lw      r8,  [r0, 0x80]
	mtcr    r8, cr0
	nop!
	nop!
	nop!
	nop!
	nop
	lw      r8,  [r0, 0x20]
	lw      r9,  [r0, 0x24]
	addi    r0, 0xa4
	rte
	nop
	nop
	nop
	nop
