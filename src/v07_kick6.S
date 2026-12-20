@ v07_kick3.S (v4): CP Thumb trampoline with DACR save/set(manager)/restore around
@ accesses to kick_data (lives in RX code page, so normal stores would fault).
@ kick_data[0]=flag, [1]=entry_count, [2]=kicked_count, [3]=setter_rc.
@ Hook: B.W at 0x004A7E7A (was blx 0x5D5B90) -> 0x00597300.
.syntax unified
.cpu cortex-a9
.thumb
.section .text

.global kick_entry
.thumb_func
kick_entry:
    push.w {r0-r3, r4, r5, r12, lr}
    mrc    p15, 0, r4, c3, c0, 0
    mov.w  r5, #0xFFFFFFFF
    mcr    p15, 0, r5, c3, c0, 0
    isb
    ldr.w  r12, =kick_data
    ldr    r0, [r12, #4]
    adds   r0, #1
    str    r0, [r12, #4]
    ldr    r0, [r12]
    cbz    r0, 1f
    movs   r0, #0
    str    r0, [r12]
    ldr    r0, [r12, #8]
    adds   r0, #1
    str    r0, [r12, #8]
    mov    r0, r12
    mcr    p15, 0, r0, c7, c10, 1
    mcr    p15, 0, r4, c3, c0, 0
    isb
    ldr.w  r0, =0x0229A890      @ CP-side store of output0 dirty flag = 1 (avoids DMA/cache mismatch)
    movs   r1, #1
    str    r1, [r0]
    movs   r0, #0
    bl     0xBC64FE
    mrc    p15, 0, r4, c3, c0, 0
    mov.w  r5, #0xFFFFFFFF
    mcr    p15, 0, r5, c3, c0, 0
    isb
    ldr.w  r12, =kick_data
    str    r0, [r12, #12]
    mcr    p15, 0, r12, c7, c10, 1
    mcr    p15, 0, r4, c3, c0, 0
    isb
    b      2f
1:
    mov    r0, r12
    mcr    p15, 0, r0, c7, c10, 1
    mcr    p15, 0, r4, c3, c0, 0
    isb
2:
    pop.w  {r0-r3, r4, r5, r12, lr}
    ldr.w  r12, =0x5D5B90
    blx    r12
    ldr.w  lr, =0x4A7E7F
    bx     lr
.ltorg
.align 5
kick_data:
    .word 0
    .word 0
    .word 0
    .word 0
