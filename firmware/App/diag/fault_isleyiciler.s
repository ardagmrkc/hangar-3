;
; fault_isleyiciler.s - fault isleyicileri ve fault_assert trambolini (F5, IAR)
;
; Kaynak: tasarim dokumani "Fault yakalama ve satir tespiti". Isleyiciler
; startup dosyasindaki PUBWEAK donguleri ezer. Her biri istisna anindaki
; yigini (EXC_RETURN bit 2: 0 MSP, 1 PSP) r0'a, EXC_RETURN'u r1'e, fault
; tipini r2'ye koyup C'deki fault_capture'a atlar (geri donmez: kayit +
; NVIC_SystemReset).
;
; fault_assert(file, line): configASSERT'in cagirdigi giris. Donus adresi
; (assert satirinin hemen arkasi) r2'ye konur; C tarafi PC olarak saklar.
; PC'deki addr2line PC - 1 ile assert satirini bulur.
;
        SECTION .text:CODE:NOROOT:REORDER(2)
        THUMB

        PUBLIC  HardFault_Handler
        PUBLIC  MemManage_Handler
        PUBLIC  BusFault_Handler
        PUBLIC  UsageFault_Handler
        PUBLIC  fault_assert
        EXTERN  fault_capture
        EXTERN  fault_assert_kaydet

HardFault_Handler
        TST     LR, #4
        ITE     EQ
        MRSEQ   R0, MSP
        MRSNE   R0, PSP
        MOV     R1, LR
        MOVS    R2, #1                  ; FAULT_HARD
        B       fault_capture

MemManage_Handler
        TST     LR, #4
        ITE     EQ
        MRSEQ   R0, MSP
        MRSNE   R0, PSP
        MOV     R1, LR
        MOVS    R2, #2                  ; FAULT_MEM
        B       fault_capture

BusFault_Handler
        TST     LR, #4
        ITE     EQ
        MRSEQ   R0, MSP
        MRSNE   R0, PSP
        MOV     R1, LR
        MOVS    R2, #3                  ; FAULT_BUS
        B       fault_capture

UsageFault_Handler
        TST     LR, #4
        ITE     EQ
        MRSEQ   R0, MSP
        MRSNE   R0, PSP
        MOV     R1, LR
        MOVS    R2, #4                  ; FAULT_USAGE
        B       fault_capture

fault_assert
        MOV     R2, LR
        B       fault_assert_kaydet

        END
