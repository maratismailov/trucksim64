    .section .text
    .set noreorder
    .set noat

    .globl _start
    .extern boot
    .extern _gp
    .extern __bss_start
    .extern __bss_end

_start:
    /* Set global pointer */
    la      $gp, _gp

    /* Clear BSS segment (word-aligned) */
    la      $t0, __bss_start
    la      $t1, __bss_end
1:
    beq     $t0, $t1, 2f
    nop
    sw      $zero, 0($t0)
    addiu   $t0, $t0, 4
    j       1b
    nop
2:
    /* Set up initial boot stack (16-byte aligned) and jump into C boot() */
    la      $sp, _boot_stack_top
    addiu   $sp, $sp, -16
    jal     boot
    nop

3:
    j       3b
    nop

    .section .bss
    .align 4
_boot_stack:
    .space 4096
_boot_stack_top:
