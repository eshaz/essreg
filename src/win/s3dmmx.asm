; The stream's kernels with MMX for ess3d.exe: src/s3dstrm.c's C kernels,
; step for step, for 16-bit Windows (Watcom large model, __cdecl).
;
; Usage:
;   int __cdecl s3dsm_cpu(void);
;     1 if the CPU has MMX (CPUID 1, EDX bit 23), else 0
;   void __cdecl s3dsm_convert(s16 *out, const u8 *raw, unsigned n,
;                              s16 dcl, s16 dcr);
;   void __cdecl s3dsm_measure(const s16 *x, unsigned n,
;                              struct s3ds_sums *s);
;   void __cdecl s3dsm_decay(u8 *p, unsigned n, u8 amount);
;   void __cdecl s3dsm_plot(u8 *p, const s16 *x, unsigned n, s16 k,
;                           u8 inc);
;   void __cdecl s3dsm_shade(u8 *row, const u8 *src, unsigned n, u8 base);
;
; Notes:
;
; Each takes far pointers, keeps BP, SI, DI and DS, and the upper halves of
; the 32-bit registers but EAX's and EDX's, and ends with EMMS, so the x87
; is free again for the caller. n is even for the samples, and a multiple of
; 8 for the bytes, as s3dstrm.h says. Assembled with -DBIN, the file is a
; flat binary that starts with a table of the routines' offsets, which
; tests/test_s3dmmx.py runs in a CPU emulator against the C kernels.
;
; (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
;
; Licensed under GPL Version 3.0

        cpu     586

%ifdef BIN
        bits    16
        org     0
        dw      _s3dsm_cpu, _s3dsm_convert, _s3dsm_measure, _s3dsm_decay
        dw      _s3dsm_plot, _s3dsm_shade
%else
        bits    16
segment S3DMMX_TEXT public class=CODE use16 align=16
        global  _s3dsm_cpu, _s3dsm_convert, _s3dsm_measure, _s3dsm_decay
        global  _s3dsm_plot, _s3dsm_shade
%endif

SIDE    equ     88                      ; S3DS_SIDE
MID     equ     44                      ; S3DS_MID

; the arguments, after push bp / mov bp,sp
%define ARG(n) [bp + 6 + (n)]

        align   8
mask_lo dw      0FFFFh, 0, 0FFFFh, 0    ; the left samples' words
mask_hi dw      0, 0FFFFh, 0, 0FFFFh    ; the right samples'

; --- int s3dsm_cpu(void) ------------------------------------------------------

_s3dsm_cpu:
        pushfd
        push    ecx
        push    ebx
        pushfd                          ; can EFLAGS.ID (bit 21) change?
        pop     eax
        mov     ecx, eax
        xor     eax, 200000h
        push    eax
        popfd
        pushfd
        pop     eax
        xor     eax, ecx
        xor     dx, dx
        test    eax, 200000h
        jz      .done                   ; no CPUID
        mov     eax, 1
        cpuid
        test    edx, 800000h            ; MMX
        mov     dx, 0
        jz      .done
        inc     dx
.done:  mov     ax, dx
        pop     ebx
        pop     ecx
        popfd
        retf

; --- void s3dsm_convert(out, raw, n, dcl, dcr) -------------------------------
; out = dc - (w ^ 8000h), saturated, two samples at a time

_s3dsm_convert:
        push    bp
        mov     bp, sp
        push    ds
        push    esi
        push    edi
        push    ecx
        les     di, ARG(0)              ; out
        lds     si, ARG(4)              ; raw
        mov     cx, ARG(8)              ; n
        shr     cx, 1
        jz      .done
        pcmpeqw mm7, mm7
        psllw   mm7, 15                 ; 8000h in each word
        mov     ax, ARG(12)             ; dcr
        shl     eax, 16
        mov     ax, ARG(10)             ; dcl
        movd    mm6, eax
        punpckldq mm6, mm6              ; dcl dcr dcl dcr
.loop:  movq    mm0, [si]
        pxor    mm0, mm7
        movq    mm1, mm6
        psubsw  mm1, mm0
        movq    [es:di], mm1
        add     si, 8
        add     di, 8
        dec     cx
        jnz     .loop
.done:  emms
        pop     ecx
        pop     edi
        pop     esi
        pop     ds
        pop     bp
        retf

; --- void s3dsm_measure(x, n, s) ----------------------------------------------
; mm0 ll, mm1 rr, mm2 lr, mm3 the sums of l and r, mm4 the peaks

_s3dsm_measure:
        push    bp
        mov     bp, sp
        push    ds
        push    esi
        push    edi
        push    ecx
        lds     si, ARG(0)              ; x
        mov     cx, ARG(4)              ; n
        pxor    mm0, mm0
        pxor    mm1, mm1
        pxor    mm2, mm2
        pxor    mm3, mm3
        pxor    mm4, mm4
        shr     cx, 1
        jz      .store
.loop:  movq    mm5, [si]               ; l0 r0 l1 r1
        ; the sums: each word to a dword, sign extended
        movq    mm6, mm5
        punpcklwd mm6, mm6              ; l0 l0 r0 r0
        psrad   mm6, 16                 ; l0, r0
        paddd   mm3, mm6
        movq    mm6, mm5
        punpckhwd mm6, mm6              ; l1 l1 r1 r1
        psrad   mm6, 16                 ; l1, r1
        paddd   mm3, mm6
        ; the peaks: |v|, saturated, and the larger of it and the peak
        movq    mm6, mm5
        psraw   mm6, 15
        movq    mm7, mm5
        pxor    mm7, mm6
        psubsw  mm7, mm6
        psubusw mm7, mm4
        paddw   mm4, mm7
        ; the squares and the product of the samples less 4 bits
        psraw   mm5, 4                  ; a0 b0 a1 b1
        movq    mm6, mm5
        pand    mm6, [cs:mask_lo]       ; a0 0 a1 0
        pmaddwd mm6, mm5                ; a0^2, a1^2
        paddd   mm0, mm6
        movq    mm6, mm5
        pand    mm6, [cs:mask_hi]       ; 0 b0 0 b1
        pmaddwd mm6, mm5                ; b0^2, b1^2
        paddd   mm1, mm6
        movq    mm6, mm5
        psrld   mm6, 16                 ; b0 0 b1 0
        pmaddwd mm6, mm5                ; a0 b0, a1 b1
        paddd   mm2, mm6
        add     si, 8
        dec     cx
        jnz     .loop
.store: les     di, ARG(6)              ; s
        movq    mm6, mm0
        psrlq   mm6, 32
        paddd   mm6, mm0
        movd    [es:di], mm6            ; ll
        movq    mm6, mm1
        psrlq   mm6, 32
        paddd   mm6, mm1
        movd    [es:di + 4], mm6        ; rr
        movq    mm6, mm2
        psrlq   mm6, 32
        paddd   mm6, mm2
        movd    [es:di + 8], mm6        ; lr
        movd    [es:di + 12], mm3       ; l
        psrlq   mm3, 32
        movd    [es:di + 16], mm3       ; r
        movq    mm6, mm4                ; the two samples' peaks joined
        psrlq   mm6, 32
        psubusw mm6, mm4
        paddw   mm4, mm6
        movd    [es:di + 20], mm4       ; pl, pr
        emms
        pop     ecx
        pop     edi
        pop     esi
        pop     ds
        pop     bp
        retf

; --- void s3dsm_decay(p, n, amount) -------------------------------------------

_s3dsm_decay:
        push    bp
        mov     bp, sp
        push    edi
        push    ecx
        les     di, ARG(0)              ; p
        mov     cx, ARG(4)              ; n
        shr     cx, 3
        jz      .done
        movzx   eax, byte ARG(6)        ; amount
        imul    eax, eax, 01010101h
        movd    mm1, eax
        punpckldq mm1, mm1
.loop:  movq    mm0, [es:di]
        psubusb mm0, mm1
        movq    [es:di], mm0
        add     di, 8
        dec     cx
        jnz     .loop
.done:  emms
        pop     ecx
        pop     edi
        pop     bp
        retf

; --- void s3dsm_plot(p, x, n, k, inc) -----------------------------------------
; two samples' places at a time with MMX, then each lit if it falls inside

; a sample's place from its words at [bp-8 + px] and [bp-8 + py]: lit, or
; left alone outside
%macro  PLOT    2
        mov     ax, [bp - 8 + %1]
        cmp     ax, SIDE
        jae     %%skip
        mov     dx, [bp - 8 + %2]
        cmp     dx, SIDE
        jae     %%skip
        imul    dx, dx, SIDE
        add     ax, dx
        add     ax, di
        mov     bx, ax
        mov     al, [es:bx]
        add     al, ARG(12)             ; inc
        jnc     %%ok
        mov     al, 255
%%ok:   mov     [es:bx], al
%%skip:
%endmacro

_s3dsm_plot:
        push    bp
        mov     bp, sp
        sub     sp, 8                   ; px0 px1 py0 py1
        push    ds
        push    esi
        push    edi
        push    ebx
        push    ecx
        les     di, ARG(0)              ; p
        lds     si, ARG(4)              ; x
        mov     cx, ARG(8)              ; n
        shr     cx, 1
        jz      .done
        mov     ax, ARG(10)             ; k
        shl     eax, 16
        mov     ax, ARG(10)
        neg     ax
        movd    mm6, eax
        punpckldq mm6, mm6              ; -k k -k k
        mov     ax, ARG(10)
        neg     ax
        movzx   eax, ax
        mov     edx, eax
        shl     edx, 16
        or      eax, edx
        movd    mm5, eax
        punpckldq mm5, mm5              ; -k in each word
        mov     eax, (MID << 16) | MID
        movd    mm4, eax
        punpckldq mm4, mm4
.loop:  movq    mm0, [si]               ; l0 r0 l1 r1
        movq    mm1, mm0
        pmaddwd mm0, mm6                ; (r - l) k
        pmaddwd mm1, mm5                ; -(l + r) k
        psrad   mm0, 16
        psrad   mm1, 16
        packssdw mm0, mm1               ; dx0 dx1 dy0 dy1
        paddw   mm0, mm4
        movq    [bp - 8], mm0
        PLOT    0, 4
        PLOT    2, 6
        add     si, 8
        dec     cx
        jnz     .loop
.done:  emms
        pop     ecx
        pop     ebx
        pop     edi
        pop     esi
        pop     ds
        mov     sp, bp
        pop     bp
        retf

; --- void s3dsm_shade(row, src, n, base) --------------------------------------
; row = src ? base + (src >> 5) : row, 8 pixels at a time

_s3dsm_shade:
        push    bp
        mov     bp, sp
        push    ds
        push    esi
        push    edi
        push    ecx
        les     di, ARG(0)              ; row
        lds     si, ARG(4)              ; src
        mov     cx, ARG(8)              ; n
        shr     cx, 3
        jz      .done
        movzx   eax, byte ARG(10)       ; base
        imul    eax, eax, 01010101h
        movd    mm7, eax
        punpckldq mm7, mm7
        mov     eax, 07070707h
        movd    mm6, eax
        punpckldq mm6, mm6
        pxor    mm5, mm5
.loop:  movq    mm0, [si]
        movq    mm1, mm0
        psrlw   mm1, 5
        pand    mm1, mm6
        paddb   mm1, mm7                ; base + (src >> 5)
        pcmpeqb mm0, mm5                ; dark where src is 0
        movq    mm2, [es:di]
        pand    mm2, mm0
        pandn   mm0, mm1
        por     mm0, mm2
        movq    [es:di], mm0
        add     si, 8
        add     di, 8
        dec     cx
        jnz     .loop
.done:  emms
        pop     ecx
        pop     edi
        pop     esi
        pop     ds
        pop     bp
        retf
