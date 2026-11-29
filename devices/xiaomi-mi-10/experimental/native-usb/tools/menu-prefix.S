/* Stock ABL provides x0 = final DTB. Keep the Linux Image at a 2 MiB offset. */
.text
.global _start
_start:
    b entry
    .long 0
    .quad TEXT_OFFSET, COMBINED_MEM_SIZE, KERNEL_FLAGS
    .quad 0, 0, 0
    .ascii "ARM\x64"
    .long 0
entry:
    adr x9, _start
    add x10, x9, #0x200, lsl #12   /* entry of original Linux */
    ldr x11, =IOS_OFFSET
    add x11, x11, x9
    ldr x12, =COMBINED_FILE_SIZE
    add x12, x12, x9
    ldr x13, =0xa0000000
    cmp x9, x13
    b.lo fallback
    ldr x13, =0xa9000000
    cmp x12, x13
    b.hi fallback
    cbz x0, fallback
    tst x0, #7
    b.ne fallback
    ldr w5, [x0]
    ldr w6, =0xedfe0dd0
    cmp w5, w6
    b.ne fallback
    ldr w4, [x0, #4]
    rev w4, w4
    cmp w4, #40
    b.lo fallback
    cmp w4, #0x200, lsl #12
    b.hi fallback
    /* memmove the ABL tree to reserved memory, without changing it. */
    mov x5, x0
    mov x6, x13
    mov w7, w4
    cmp x5, x6
    b.hs forwards
    add x5, x5, x7
    add x6, x6, x7
backwards:
    ldrb w8, [x5, #-1]!
    strb w8, [x6, #-1]!
    subs w7, w7, #1
    b.ne backwards
    b record
forwards:
    ldrb w8, [x5], #1
    strb w8, [x6], #1
    subs w7, w7, #1
    b.ne forwards
record:
    ldr x5, =0xa9200000
    ldr x6, =0x314c42414d494d55
    stp x6, x10, [x5]
    stp x13, x4, [x5, #16]
    dsb sy
    br x11
fallback:
    mov x1, xzr
    mov x2, xzr
    mov x3, xzr
    br x10
.ltorg
