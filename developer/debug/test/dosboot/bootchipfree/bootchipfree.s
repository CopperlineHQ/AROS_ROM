/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    make_adf.py selects the test, adds the boot block checksum and fills
    the other blocks with a known pattern.

    For the fixed-address tests, use 2 MiB Chip RAM and no Fast RAM.
    Boot bootchipfree.adf in DF0: from power-on, or insert bootchipfree-late.adf
    once the screen asking for a disk shows.

    When Kickstart 3.1 runs a boot block from power-on, one free Chip RAM
    chunk spans 0x11D50 to 6 KiB below the top. After a disk is inserted
    late, one spans 0x121C0 to 0x36D28. Trackloaders rely on that: they
    load to fixed addresses such as 0x20000 without allocating the memory,
    with the boot I/O request or their own disk code.

    The boot block checks that one free chunk of the Chip RAM MemHeader
    covers the span and overwrites the span, as a trackloader may. The span
    runs from 0x12000 to 64 KiB below the top of Chip RAM, or from 0x12200
    to 0x36000 on the late disk. It then reads two blocks to 0x20000, as
    Automa does, and a whole track to 0x30000, through the boot request,
    and checks the data. If the span is not free it reads nothing, since
    the reads would overwrite live memory.

    For bootchipfree-alloc.adf, cold boot a PAL A500 or A500 Plus with
    1 MiB Chip RAM, no other RAM, one drive and no expansion boards
    (identify = false in Copperline). The boot block instead requests
    928 KiB of contiguous Chip RAM before DOS starts. Starting optional
    residents eagerly leaves too little room for this allocation.

    Every line of output starts with "BOOT CHIP FREE" and goes through
    RawPutChar(). The last one is "BOOT CHIP FREE TEST: <n> failures".
    The boot block then waits forever.
*/

        .equ    TOP_KEPT, 0x10000
        .equ    LOAD_SHORT, 0x20000
        .equ    LOAD_TRACK, 0x30000
        .equ    FILL, 0xA5C35A3C

        /* exec.library */
        .equ    FirstScreen, 60
        .equ    LibList, 378
        .equ    LVOFindName, -276
        .equ    MemList, 322
        .equ    LVOForbid, -132
        .equ    LVOPermit, -138
        .equ    LVOAllocMem, -198
        .equ    LVOFreeMem, -210
        .equ    LVOAvailMem, -216
        .equ    LVOWait, -318
        .equ    LVODoIO, -456
        .equ    LVORawPutChar, -516
        .equ    LVORawDoFmt, -522
        .equ    mh_Attributes, 14
        .equ    mh_First, 16
        .equ    mh_Lower, 20
        .equ    mh_Upper, 24
        .equ    mc_Bytes, 4
        .equ    MEMB_CHIP, 1
        .equ    MEMF_CHIP, (1<<MEMB_CHIP)
        .equ    MEMF_LARGEST, 0x20000

        /* trackdisk.device */
        .equ    io_Command, 28
        .equ    io_Error, 31
        .equ    io_Actual, 32
        .equ    io_Length, 36
        .equ    io_Data, 40
        .equ    io_Offset, 44
        .equ    CMD_READ, 2
        .equ    TD_MOTOR, 9

        .text
        .ascii  "DOS"
        .byte   0
        .long   0               /* checksum */
        .long   880             /* root block */

/* Entry: A1 = boot I/O request, A6 = SysBase. */
entry:
        bra.s   start

/* The span to check, set by make_adf.py. An end of 0 stands for TOP_KEPT
   below the top of Chip RAM. A start of 0 requests an allocation
   of span_end bytes instead. */
span_low:
        .long   0x12000
span_end:
        .long   0

start:
        move.l  %a1,%a5
        moveq   #0,%d7          /* failures */
        /* A late insert must release the boot display without opening
           Workbench. Inspect Intuition without opening a new library. */
        lea     LibList(%a6),%a0
        lea     intuition_name(%pc),%a1
        jsr     LVOFindName(%a6)
        tst.l   %d0
        beq.s   1f
        move.l  %d0,%a0
        move.l  FirstScreen(%a0),%d0
        beq.s   1f
        addq.l  #1,%d7
1:      move.l  %d0,-(%sp)
        moveq   #MEMF_CHIP,%d1
        jsr     LVOAvailMem(%a6)
        move.l  %d0,-(%sp)
        move.l  %sp,%a1
        lea     msg_screen(%pc),%a0
        bsr     print
        addq.l  #8,%sp
        move.l  span_low(%pc),%d0
        beq     allocate
        move.l  %d0,%a4
        moveq   #0,%d6          /* the span is free */

        jsr     LVOForbid(%a6)
        bsr     find_chunk
        tst.l   %d5
        beq.s   1f
        cmp.l   %d5,%d4
        bcs.s   1f

        /* Overwrite the span. Keep the chunk header if it starts there. */
        move.l  %a4,%a0
        move.l  %d3,%d0
        addq.l  #8,%d0
        cmp.l   %a0,%d0
        bls.s   2f
        move.l  %d0,%a0
2:      move.l  %d5,%d0
        sub.l   %a0,%d0
        bls.s   1f
        lsr.l   #2,%d0
        beq.s   1f
        move.l  #FILL,%d1
3:      move.l  %d1,(%a0)+
        subq.l  #1,%d0
        bne.s   3b
        moveq   #1,%d6
        bra.s   4f
1:      addq.l  #1,%d7
4:      jsr     LVOPermit(%a6)

        move.l  %d5,-(%sp)
        move.l  %a4,-(%sp)
        move.l  %d4,-(%sp)
        move.l  %d3,-(%sp)
        move.l  %sp,%a1
        lea     msg_chunk(%pc),%a0
        bsr     print
        lea     16(%sp),%sp
        tst.l   %d6
        beq.s   done

        move.l  #LOAD_SHORT,%a2
        moveq   #2,%d2
        moveq   #2,%d3
        bsr     read_check
        move.l  #LOAD_TRACK,%a2
        move.l  #880,%d2
        moveq   #11,%d3
        bsr     read_check

        move.w  #TD_MOTOR,io_Command(%a5)
        clr.l   io_Length(%a5)
        move.l  %a5,%a1
        jsr     LVODoIO(%a6)

done:
        move.l  %d7,-(%sp)
        move.l  %sp,%a1
        lea     msg_result(%pc),%a0
        bsr     print
        addq.l  #4,%sp
5:      moveq   #0,%d0
        jsr     LVOWait(%a6)
        bra.s   5b

/* Measure before allocating or printing. The allocation itself determines
   success, since Exec can release memory when servicing the request. */
allocate:
        move.l  #MEMF_LARGEST+MEMF_CHIP,%d1
        jsr     LVOAvailMem(%a6)
        move.l  %d0,%d5
        move.l  span_end(%pc),%d6
        move.l  %d6,%d0
        moveq   #MEMF_CHIP,%d1
        jsr     LVOAllocMem(%a6)
        tst.l   %d0
        beq.s   1f
        move.l  %d0,%a1
        move.l  %d6,%d0
        jsr     LVOFreeMem(%a6)
        bra.s   2f
1:      addq.l  #1,%d7
2:      move.l  %d6,-(%sp)
        move.l  %d5,-(%sp)
        move.l  %sp,%a1
        lea     msg_alloc(%pc),%a0
        bsr     print
        addq.l  #8,%sp
        bra     done

/* Find the free chunk of the Chip RAM MemHeader that holds A4, the start
   of the span. Returns D3/D4 = chunk start/end (0 if A4 is not free) and
   D5 = where the free span must reach (0 if no Chip RAM holds A4). */
find_chunk:
        moveq   #0,%d3
        moveq   #0,%d4
        moveq   #0,%d5
        move.l  MemList(%a6),%a0
1:      tst.l   (%a0)
        beq.s   9f
        btst    #MEMB_CHIP,mh_Attributes+1(%a0)
        beq.s   2f
        cmp.l   mh_Lower(%a0),%a4
        bcs.s   2f
        cmp.l   mh_Upper(%a0),%a4
        bcs.s   3f
2:      move.l  (%a0),%a0
        bra.s   1b
3:      move.l  span_end(%pc),%d5
        bne.s   6f
        move.l  mh_Upper(%a0),%d5
        sub.l   #TOP_KEPT,%d5
6:      move.l  mh_First(%a0),%a0
4:      move.l  %a0,%d0
        beq.s   9f
        cmp.l   %a4,%d0
        bhi.s   9f
        move.l  %d0,%d1
        add.l   mc_Bytes(%a0),%d1
        cmp.l   %a4,%d1
        bhi.s   5f
        move.l  (%a0),%a0
        bra.s   4b
5:      move.l  %d0,%d3
        move.l  %d1,%d4
9:      rts

/* Read D3 blocks from block D2 to A2 with the boot request and check
   them against the pattern of make_adf.py. Counts a failure in D7. */
read_check:
        move.w  #CMD_READ,io_Command(%a5)
        move.l  %a2,io_Data(%a5)
        moveq   #9,%d1
        move.l  %d3,%d0
        lsl.l   %d1,%d0
        move.l  %d0,io_Length(%a5)
        move.l  %d2,%d0
        lsl.l   %d1,%d0
        move.l  %d0,io_Offset(%a5)
        move.l  %a5,%a1
        jsr     LVODoIO(%a6)
        moveq   #0,%d0
        move.b  io_Error(%a5),%d0
        bne.s   7f
        move.l  io_Actual(%a5),%d0
        cmp.l   io_Length(%a5),%d0
        beq.s   1f
        moveq   #-1,%d0
7:      move.l  %d0,-(%sp)
        move.l  %a2,-(%sp)
        lea     msg_ioerr(%pc),%a0
        bra.s   8f

        /* Byte o of block s holds (s * 39 + o * 17 + (o >> 3)) & 255. */
1:      move.l  %a2,%a0
2:      move.l  %d2,%d4
        mulu.w  #39,%d4
        moveq   #0,%d1
3:      move.l  %d1,%d0
        mulu.w  #17,%d0
        move.l  %d1,%d5
        lsr.l   #3,%d5
        add.l   %d5,%d0
        add.l   %d4,%d0
        cmp.b   (%a0)+,%d0
        bne.s   6f
        addq.l  #1,%d1
        cmp.l   #512,%d1
        bne.s   3b
        addq.l  #1,%d2
        subq.l  #1,%d3
        bne.s   2b
        rts
6:      subq.l  #1,%a0
        move.l  %a0,-(%sp)
        move.l  %a2,-(%sp)
        lea     msg_data(%pc),%a0
8:      move.l  %sp,%a1
        bsr.s   print
        addq.l  #8,%sp
        addq.l  #1,%d7
        rts

/* RawDoFmt() format A0 with arguments A1 to RawPutChar(). */
print:
        movem.l %a2-%a3,-(%sp)
        lea     putch(%pc),%a2
        sub.l   %a3,%a3
        jsr     LVORawDoFmt(%a6)
        movem.l (%sp)+,%a2-%a3
        rts

putch:
        tst.b   %d0
        beq.s   1f
        movem.l %d0-%d1/%a0-%a1/%a6,-(%sp)
        move.l  4.w,%a6
        jsr     LVORawPutChar(%a6)
        movem.l (%sp)+,%d0-%d1/%a0-%a1/%a6
1:      rts

intuition_name:
        .asciz  "intuition.library"
msg_screen:
        .asciz  "BOOT CHIP FREE: chip %ld, FirstScreen %08lx\n"
msg_alloc:
        .asciz  "BOOT CHIP FREE: largest %ld, request %ld\n"
msg_chunk:
        .asciz  "BOOT CHIP FREE: chunk %08lx-%08lx, need %08lx-%08lx\n"
msg_ioerr:
        .asciz  "BOOT CHIP FREE FAIL: read to %08lx, error %ld\n"
msg_data:
        .asciz  "BOOT CHIP FREE FAIL: read to %08lx, wrong data at %08lx\n"
msg_result:
        .asciz  "BOOT CHIP FREE TEST: %ld failures\n"
