/* AArch64 code templates for hoa_hook.c.
 * Both sections are read-only data. The trampoline is copied to executable
 * memory and its three pointer literals are filled in for each hook.
 */
.section .rodata.hoa_trampoline, "a", %progbits
.p2align 3
.global hoa_tramp_start, hoa_tramp_literals, hoa_tramp_end
.hidden hoa_tramp_start, hoa_tramp_literals, hoa_tramp_end
hoa_tramp_start:
    sub sp, sp, #208
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp q0, q1, [sp, #64]
    stp q2, q3, [sp, #96]
    stp q4, q5, [sp, #128]
    stp q6, q7, [sp, #160]
    stp x29, x30, [sp, #192]
    ldr x0, .Lhoa_tramp_ctx
    mov x1, sp
    ldr x16, .Lhoa_tramp_logger
    blr x16
    ldp x29, x30, [sp, #192]
    ldp q6, q7, [sp, #160]
    ldp q4, q5, [sp, #128]
    ldp q2, q3, [sp, #96]
    ldp q0, q1, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp]
    add sp, sp, #208
    ldr x16, .Lhoa_tramp_resume
    br x16
.p2align 3
hoa_tramp_literals:
.Lhoa_tramp_ctx:    .quad 0
.Lhoa_tramp_logger: .quad 0
.Lhoa_tramp_resume: .quad 0
hoa_tramp_end:

/* Representative encodings for the instruction decoder and branch emitter. */
.section .rodata.hoa_opcodes, "a", %progbits
.p2align 2
.global hoa_opcode_adr, hoa_opcode_ldr, hoa_opcode_b
.global hoa_opcode_b_cond, hoa_opcode_cbz, hoa_opcode_tbz, hoa_absolute_branch
.hidden hoa_opcode_adr, hoa_opcode_ldr, hoa_opcode_b
.hidden hoa_opcode_b_cond, hoa_opcode_cbz, hoa_opcode_tbz, hoa_absolute_branch
hoa_opcode_adr:    adr x0, #0
hoa_opcode_ldr:    ldr w0, #0
hoa_opcode_b:      b #0
hoa_opcode_b_cond: b.eq #0
hoa_opcode_cbz:    cbz w0, #0
hoa_opcode_tbz:    tbz w0, #0, #0
hoa_absolute_branch:
    ldr x16, #8
    br x16

.section .note.GNU-stack, "", %progbits
