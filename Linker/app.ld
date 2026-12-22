/******************************************************************************
 * Copyright (C) 2022-2025, Xiaohua Semiconductor Co., Ltd. All rights reserved.
 *
 * This software component is licensed by XHSC under BSD 3-Clause license
 * (the "License"); You may not use this file except in compliance with the
 * License. You may obtain a copy of the License at:
 *                    opensource.org/licenses/BSD-3-Clause
 *
 */
/*****************************************************************************/
/*  File        HC32F460xE.ld                                                */
/*  Abstract    Linker script for HC32F460 Device with                       */
/*              512KByte FLASH, 192KByte RAM                                 */
/*  Version     V1.0                                                         */
/*  Date        2022-03-31                                                   */
/*****************************************************************************/
/* OTP section implementation.
   You need to pay attention to the size of the specified OTP block.
   Take two OTP blocks for example. */
__OTP_DATA_BASE = 0x03000C00;
__OTP_LOCK_BASE = 0x03000FC0;
/* OTP block 0 */
__OTP_DATA_B0_START  = 0x03000C00;
__OTP_LOCK_B0_START  = 0x03000FC0;
__OTP_DATA_B0_OFFSET = __OTP_DATA_B0_START - __OTP_DATA_BASE;
__OTP_LOCK_B0_OFFSET = __OTP_LOCK_B0_START - __OTP_LOCK_BASE;
/* OTP block 1 */
__OTP_DATA_B1_START  = 0x03000C40;
__OTP_LOCK_B1_START  = 0x03000FC4;
__OTP_DATA_B1_OFFSET = __OTP_DATA_B1_START - __OTP_DATA_BASE;
__OTP_LOCK_B1_OFFSET = __OTP_LOCK_B1_START - __OTP_LOCK_BASE;

FLASH_ORIGIN = DEFINED(FLASH_ORIGIN) ? FLASH_ORIGIN : 0x00010200;
FLASH_LENGTH = DEFINED(FLASH_LENGTH) ? FLASH_LENGTH : 0x0002FA00;
APP_STACK_SIZE = 0x2000;
/* Use contiguous memory regions for simple. */
MEMORY
{
    FLASH       (rx): ORIGIN = FLASH_ORIGIN, LENGTH = FLASH_LENGTH
    OTP_DATA    (rx): ORIGIN = 0x03000C00, LENGTH = 960
    OTP_LOCK    (rx): ORIGIN = 0x03000FC0, LENGTH = 60
    RAM        (xrw): ORIGIN = 0x1FFF8000, LENGTH = 188K
    RET_RAM    (xrw): ORIGIN = 0x200F0000, LENGTH = 4K
}

ENTRY(Reset_Handler)

SECTIONS
{
    ASSERT(FLASH_ORIGIN == 0x00010200, "App vector must follow MCUboot header")
    ASSERT(FLASH_LENGTH == 0x0002FA00, "App link region has invalid size")
    .vectors :
    {
        . = ALIGN(4);
        KEEP(*(.vectors))
        . = ALIGN(4);
    } >FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_frame)

        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } >FLASH

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } >FLASH

    .ARM.extab (READONLY) :
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >FLASH

    __exidx_start = .;
    .ARM.exidx (READONLY) :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } >FLASH
    __exidx_end = .;

    .preinit_array (READONLY) :
    {
        . = ALIGN(4);
        /* preinit data */
        PROVIDE_HIDDEN (__preinit_array_start = .);
        KEEP(*(.preinit_array))
        PROVIDE_HIDDEN (__preinit_array_end = .);
        . = ALIGN(4);
    } >FLASH

    .init_array (READONLY) :
    {
        . = ALIGN(4);
        /* init data */
        PROVIDE_HIDDEN (__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        PROVIDE_HIDDEN (__init_array_end = .);
        . = ALIGN(4);
    } >FLASH

    .fini_array (READONLY) :
    {
        . = ALIGN(4);
        /* finit data */
        PROVIDE_HIDDEN (__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array))
        PROVIDE_HIDDEN (__fini_array_end = .);
        . = ALIGN(4);
    } >FLASH

    __etext = ALIGN(4);

    /* HIL 2026-11-23: FlashDB Flash reads plus printf overflowed the vendor 2 KiB stack by >=212 B and overwrote
     * SystemCoreClock at the end of .bss, so every I2C2 re-init failed. Reserve 8 KiB at the bottom of RAM so a
     * further overflow hits unmapped memory below 0x1FFF8000 and faults instead of corrupting data. */
    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        __StackLimit = .;
        *(.stack*)
        . = MAX(., __StackLimit + APP_STACK_SIZE);
        . = ALIGN(8);
        __StackTop = .;
    } >RAM
    ASSERT(__StackLimit == ORIGIN(RAM), "App stack must start at the bottom of RAM")

    .rtt_cb (NOLOAD) :
    {
        . = ALIGN(8);
        KEEP(*(.rtt_cb))
        . = ALIGN(8);
    } >RAM

    .data : AT (__etext)
    {
        . = ALIGN(4);
        __data_start__ = .;
        *(vtable)
        *(.data)
        *(.data*)
        . = ALIGN(4);
        *(.ramfunc)
        *(.ramfunc*)
        . = ALIGN(4);
        __data_end__ = .;
    } >RAM

    __etext_ret_ram = __etext + ALIGN (SIZEOF(.data), 4);
    .ret_ram_data : AT (__etext_ret_ram)
    {
        . = ALIGN(4);
        __data_start_ret_ram__ = .;
        *(.ret_ram_data)
        *(.ret_ram_data*)
        . = ALIGN(4);
        __data_end_ret_ram__ = .;
    } >RET_RAM

    /* .data and .ret_ram_data are loaded from Flash through AT(); keep their load images inside the region. */
    ASSERT(__etext_ret_ram + SIZEOF(.ret_ram_data) <= ORIGIN(FLASH) + LENGTH(FLASH), "Flash load image overflows region FLASH")

    .bss (NOLOAD):
    {
        . = ALIGN(4);
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        __bss_end__ = _ebss;
        . = ALIGN(4);
        *(.noinit*)
        . = ALIGN(4);
    } >RAM

    .ret_ram_bss :
    {
        . = ALIGN(4);
        __bss_start_ret_ram__ = .;
        *(.ret_ram_bss)
        *(.ret_ram_bss*)
        . = ALIGN(4);
        __bss_end_ret_ram__ = .;
    } >RET_RAM

    /* Application -> Boot reset request (bsp_recovery_request.c). The address is identical in Boot and App, and NOLOAD
     * keeps startup code from copying or zeroing it. */
    .boot_request (ORIGIN(RET_RAM) + LENGTH(RET_RAM) - 16) (NOLOAD) :
    {
        KEEP(*(.boot_request))
    } >RET_RAM
    ASSERT(ADDR(.boot_request) == 0x200F0FF0, "boot request must stay at the shared retention-SRAM address")
    ASSERT(SIZEOF(.boot_request) <= 16, "boot request exceeds its reserved retention-SRAM slot")
    ASSERT(__bss_end_ret_ram__ <= ADDR(.boot_request), "retention SRAM overlaps the boot request")

    .heap_stack (COPY) :
    {
        . = ALIGN(8);
        __end__ = .;
        PROVIDE(end = .);
        PROVIDE(_end = .);
        *(.heap*)
        . = ALIGN(8);
        __HeapLimit = .;
    } >RAM

    /DISCARD/ :
    {
        *(.icg_sec)
        *(.otp_b0_data*)
        *(.otp_b1_data*)
        *(.otp_b0_lock*)
        *(.otp_b1_lock*)
        libc.a (*)
        libm.a (*)
        libgcc.a (*)
    }

    .ARM.attributes 0 : { *(.ARM.attributes) }

    PROVIDE(_stack = __StackTop);
    PROVIDE(_Min_Heap_Size = __HeapLimit - __HeapBase);
    PROVIDE(_Min_Stack_Size = __StackTop - __StackLimit);

    __RamEnd = ORIGIN(RAM) + LENGTH(RAM);
    ASSERT(__StackTop - __StackLimit >= APP_STACK_SIZE, "App stack is smaller than APP_STACK_SIZE")
}
