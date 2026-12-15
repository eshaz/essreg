; The Audio 2 DAC's mode for ES1869.DRV, assembled when ES1869_FIX=1 and
; appended to segment 1 (fixed code).
;
; Notes:
;
; ESS's code reads mixer 71h and ORs in 12h before it writes it back, at
; the wave-out open (1:1157) and at every playback start (6:2DE6): 4x
; oversampling (bit 4) and asynchronous (bit 1).  Here both read 71h
; through a2_mode_read, which sets bits 4, 3 (the Audio 2 filter
; bypassed) and 2 (the Audio 1 CODEC's filter bypassed) as SYSTEM.INI
; says, and ESS's OR sets only bit 1.  So does every other write of 71h
; here: at start and resume (settings.asm), and after dual playback.
;
; By default both DACs play the samples as they are, Audio 2 not
; oversampled and both filters bypassed, and the ADC records without the
; filter too (docs/AUDIO_PIPELINE.md).  Audio2Oversampling=1 with
; Audio2Filter=1 and Audio1Filter=1 gives ESS's value back.
;
; ESS's audio2_init, at the wave-out open and close, also sets Audio 2's
; sample rate and filter clock (70h, 72h) to 0 and then to FFh, and the
; open sets the sound's rate after it: Audio 2's DAC idles on its fastest
; clocks, and its output steps when the next open slows them, a click
; before a sound once Windows closed the device after the last one.  With
; Audio2KeepsRate (the default) the open and close leave them as they are
; (a2_init_write), as the Linux driver does.
;
; ESS's audio2_stop also sets the Audio 2 volume (7Ch) to 0, right after
; each sound, which steps the DAC's DC offset to 0, a click.  With
; Audio2KeepsVolume (the default) the stop leaves 7Ch as it is
; (a2_stop_volume), and the next start writes it again.
;
; (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
;
; Licensed under GPL Version 3.0

; a2_mode_read(dev, reg), far pascal, in place of mixer_read(dev, 71h)
a2_mode_read:
        push    bp
        mov     bp,sp
        push    word [bp+8]             ; dev
        push    word [bp+6]             ; the register
        push    cs
        call    mixer_read
        test    byte [es_opts],OPT_A1_FILTER
        jnz     .a2
        or      al,A1_BYPASS
.a2:    test    byte [es_opts+1],OPT_A2_4X >> 8
        jnz     .over
        and     al,~A2_4X & 0xFF
        test    byte [es_opts+1],OPT_A2_FILTER >> 8
        jnz     .filter
.bypass:
        or      al,A2_BYPASS
        jmp     short .done
.filter:
        and     al,~A2_BYPASS & 0xFF
        jmp     short .done
.over:  or      al,A2_4X
        test    byte [es_opts+1],OPT_A2_FILTER >> 8
        jz      .bypass                 ; bit 3 as it was: ESS's value
.done:  pop     bp
        retf    4

; a2_stop_volume(dev, reg, value), far pascal, in place of ESS's
; mixer_write(dev, 7Ch, 0) at the end of audio2_stop (1:1744): with
; Audio2KeepsVolume the Audio 2 DAC keeps its volume, so that its output's
; DC offset doesn't step to 0 with it, a click after every sound; the next
; start writes 7Ch again (6:2D62).  At interrupt time too, DS = DGROUP
a2_stop_volume:
        test    byte [es_opts],OPT_A2_VOL
        jz      mixer_write
        retf    6

; a2_init_write(dev, reg, value), far pascal, in place of ESS's
; mixer_write in audio2_init (1:1174, 1:1187, 1:1192): with
; Audio2KeepsRate, 70h and 72h keep the rate and filter clock they have
a2_init_write:
        test    byte [es_opts],OPT_A2_RATE
        jz      .write
        push    bp
        mov     bp,sp
        mov     al,[bp+8]               ; the register
        pop     bp
        cmp     al,0x70
        je      .keep
        cmp     al,0x72
        jne     .write
.keep:  retf    6
.write: jmp     mixer_write
