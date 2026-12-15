; The music DAC's owner and the Synth volume, for FMKeepsDAC (fmdac.asm),
; assembled when ES1869_FIX=1 and appended to segment 5.
;
; Notes:
;
; dev+117h is 1 while FM or an ES689 has the music DAC: the mixer then
; writes the Synth line's volume to 36h, and the IIS line's otherwise
; (5:254A, 5:2B5E).  Where ESS's code gives the DAC to I2S it sets 117h to
; 0; where es_fm_dac kept the DAC on FM (DACF_KEPT), 117h stays 1.
;
; (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
;
; Licensed under GPL Version 3.0

; in place of mov byte [bx+117h],0 at the FM driver's close (5:2075), as
; push cs, call and nop, far: 1 where FM kept the music DAC, else ESS's 0.
; BX = the device; keeps every register
es_dac_bx:
        mov     byte [bx+DEV_FM_DAC],0
        test    byte [bx+DAC_STATE],DACF_KEPT
        jz      .out
        inc     byte [bx+DEV_FM_DAC]
.out:   retf

; es_synth_vol(dev), far pascal: the Synth volume (control 7) in 36h
; again, as the FM driver's open puts it there (5:1FBC), through ESS's
; mixer code, which takes the DSP itself
es_synth_vol:
        push    bp
        mov     bp,sp
        sub     sp,26h
        push    si
        mov     bx,[bp+6]               ; the device
        les     si,[bx+26h]             ; the mixer's state
        mov     ax,[es:si+2844h]        ; the line's volume, left
        mov     dx,[es:si+2846h]
        mov     [bp-0Eh],ax
        mov     [bp-0Ch],dx
        mov     ax,[es:si+2848h]        ; and right
        mov     dx,[es:si+284Ah]
        mov     [bp-0Ah],ax
        mov     [bp-8],dx
        mov     word [bp-26h],18h       ; MIXERCONTROLDETAILS: cbStruct
        mov     word [bp-24h],0
        mov     word [bp-22h],7         ; dwControlID
        mov     word [bp-20h],0
        mov     ax,[es:si+2598h]        ; cChannels
        mov     [bp-1Eh],ax
        xor     ax,ax
        mov     [bp-1Ch],ax
        mov     [bp-1Ah],ax             ; cMultipleItems
        mov     [bp-18h],ax
        mov     word [bp-16h],4         ; cbDetails
        mov     [bp-14h],ax
        lea     ax,[bp-0Eh]             ; paDetails
        mov     [bp-12h],ax
        mov     [bp-10h],ss
        push    bx                      ; mxd_set_control_details(dev,
        lea     ax,[bp-26h]             ; &details, 0)
        push    ss
        push    ax
        xor     ax,ax
        push    ax
        push    ax
        push    cs
        call    mxd_set_control_details
        pop     si
        mov     sp,bp
        pop     bp
        retf    2
