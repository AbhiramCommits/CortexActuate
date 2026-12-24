/* STM32F407 Linker Script */
/* FLASH: 1MB @ 0x08000000, RAM: 128KB @ 0x20000000 */

MEMORY
{
    FLASH (rx)      : ORIGIN = 0x08000000, LENGTH = 1024K
    SRAM (rwx)      : ORIGIN = 0x20000000, LENGTH = 128K
    CCM (rwx)       : ORIGIN = 0x10000000, LENGTH = 64K
}

SECTIONS
{
    .text :
    {
        KEEP(*(.vector_table))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
        _etext = .;
    } > FLASH

    .ARM.exidx :
    {
        *(.ARM.exidx*)
    } > FLASH

    .data :
    {
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > SRAM AT > FLASH
    _ldata = LOADADDR(.data);

    .bss :
    {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > SRAM

    .ccm (NOLOAD) :
    {
        _sccm = .;
        *(.ccm*)
        . = ALIGN(4);
        _eccm = .;
    } > CCM

    /* Startup and interrupt stack, growing down from the end of SRAM. Tasks have
     * their own static stacks. There is no heap. */
    _estack = ORIGIN(SRAM) + LENGTH(SRAM);
    ASSERT(_ebss + 4K <= _estack, "less than 4 KB left for the interrupt stack")
}

ENTRY(Reset_Handler)
