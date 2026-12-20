#include "romversion.h"

Version = ROM_VERSION
Revision= ROM_REVISION

	.text

	.globl software_reset
	.globl _start
	.align 4 

rom_start:
	.word	0x1114
_start:
software_reset:
	jmp rom_init

    // make programs that peek rom header happy

    .word 0x0000
    .word 0xffff
    .word Version
    .word Revision
    .word Version
    .word Revision
    .word 0xffff
    .word 0xffff
    .asciz "AROS ROM Operating System and Libraries"
    .asciz "Copyright \251 1995-2026 "
    .asciz "The AROS Development Team, "
    .asciz "All Rights Reserved."
    .asciz ADATE

    /* Keep vector 20's entry in the first 256 bytes of the ROM. The
     * jump preserves the original 68010+ exception frame and registers. */
    .org 0xc0
    .global rom_vector20
rom_vector20:
    jmp M68KTrapHelper_10

    /* Magic reset vector, used by some expansion ROMs and
     * softkick programs */
    .align 4
    .org   0xd0
    .global rom_magic_reset
rom_magic_reset:
    reset
    jmp rom_init
