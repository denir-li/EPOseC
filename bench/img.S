    .section .rodata
    .globl romimg, romend
romimg: .incbin "build/test.rom"
romend:
