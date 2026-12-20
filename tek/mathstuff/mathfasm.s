	lib sysdef
	lib sysfloat

    global _BADvmmulf
    global _rawSFSR
    global _rawLFSR


*
* memory-mapped FPU functions
*
    global _vmgetreg
	global _vmload0123f
	global _vmload4567f
	global _vmdotf

	global _vmftoi
	global _vmmulf
	global _vmdivf
	global _vmaddf
	global _vmsubf

*
* single precision traps
*
	global _setFSR
    global _getFSR
	global _itof
	global _ftoi
	global _ftoir
	global _addf
	global _subf
	global _mulf
	global _divf
	global _maddf

* macros for building operators
* Uniflex asm does not support parameters in macros, so this is quite nasty but helps a bit
* Flipping to LE is also quite nasty and done inline

FORMAT9     equ $3e
FORMAT11     equ $be

SRCREG		equ	11
DSTREG		equ 6
FOP9		equ 3
FOP11		equ 2

* vector load helpers
MOV_IMM_FP0		equ (1<<FOP11)+$1+(8<<SRCREG)+(0<<DSTREG)
MOV_IMM_FP1		equ (1<<FOP11)+$1+(8<<SRCREG)+(1<<DSTREG)
MOV_IMM_FP2		equ (1<<FOP11)+$1+(8<<SRCREG)+(2<<DSTREG)
MOV_IMM_FP3		equ (1<<FOP11)+$1+(8<<SRCREG)+(3<<DSTREG)
MOV_IMM_FP4		equ (1<<FOP11)+$1+(8<<SRCREG)+(4<<DSTREG)
MOV_IMM_FP5		equ (1<<FOP11)+$1+(8<<SRCREG)+(5<<DSTREG)
MOV_IMM_FP6		equ (1<<FOP11)+$1+(8<<SRCREG)+(6<<DSTREG)
MOV_IMM_FP7		equ (1<<FOP11)+$1+(8<<SRCREG)+(7<<DSTREG)

* dot product helpers
MUL_FP0_FP4		equ (12<<FOP11)+$1+(0<<SRCREG)+(4<<DSTREG)
MUL_FP1_FP5		equ (12<<FOP11)+$1+(1<<SRCREG)+(5<<DSTREG)
MUL_FP2_FP6		equ (12<<FOP11)+$1+(2<<SRCREG)+(6<<DSTREG)
MUL_FP3_FP7		equ (12<<FOP11)+$1+(3<<SRCREG)+(7<<DSTREG)
ADD_FP5_FP4		equ (0<<FOP11)+$1+(5<<SRCREG)+(4<<DSTREG)
ADD_FP6_FP4		equ (0<<FOP11)+$1+(6<<SRCREG)+(4<<DSTREG)
ADD_FP7_FP4		equ (0<<FOP11)+$1+(7<<SRCREG)+(4<<DSTREG)

ADD_IMM_IMM		equ (0<<FOP11)+$1+(8<<SRCREG)+(8<<DSTREG)
SUB_IMM_IMM		equ (4<<FOP11)+$1+(8<<SRCREG)+(8<<DSTREG)
MUL_IMM_IMM		equ (12<<FOP11)+$1+(8<<SRCREG)+(8<<DSTREG)
DIV_IMM_IMM		equ (8<<FOP11)+$1+(8<<SRCREG)+(8<<DSTREG)

* get
MOV_FP0_IMM		equ (1<<FOP11)+$1+(0<<SRCREG)+(8<<DSTREG)
MOV_FP1_IMM		equ (1<<FOP11)+$1+(1<<SRCREG)+(8<<DSTREG)
MOV_FP2_IMM		equ (1<<FOP11)+$1+(2<<SRCREG)+(8<<DSTREG)
MOV_FP3_IMM		equ (1<<FOP11)+$1+(3<<SRCREG)+(8<<DSTREG)
MOV_FP4_IMM		equ (1<<FOP11)+$1+(4<<SRCREG)+(8<<DSTREG)
MOV_FP5_IMM		equ (1<<FOP11)+$1+(5<<SRCREG)+(8<<DSTREG)
MOV_FP6_IMM		equ (1<<FOP11)+$1+(6<<SRCREG)+(8<<DSTREG)
MOV_FP7_IMM		equ (1<<FOP11)+$1+(7<<SRCREG)+(8<<DSTREG)

	text

* no swap direct LOAD and STORE of FSR
_rawLFSR
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
    move.w #FORMAT9,8(a0)
    move.w #$b42,(a0)
    move.l d0,(a0)+
    move #32,d1
0
    move.w (a0),d0
    dbpl d1,0b
	unlk a6
	rts

_rawSFSR
	link a6,#0
	move.l #$7de004,a0
    move.w #FORMAT9,8(a0)
    move.w #$3342,(a0)
    move #32,d1
0
    move.w 4(a0),d0
    dbpl d1,0b
    move.l (a0),d0
	unlk a6
	rts



_setFSR link a6,#0
	move.l 8(a6),d0
	move.l #FsetStat,d2
	trap #12
	unlk a6
	rts

_getFSR link a6,#0
	move.l #FgetStat,d2
	trap #12
	unlk a6
	rts

*
* itof(a)
*
_itof	move.l 4(sp),d0
	move.l #FItoF,d2
	trap #sysfp
	rts	

*
* ftoi(a)
*
_ftoi	move.l 4(sp),d0
	move.l #FFtoIf,d2
	trap #sysfp
	rts	

*
* ftoir(a)
*
_ftoir	move.l 4(sp),d0
	move.l #FFtoIr,d2
	trap #sysfp
	rts	

*
* addf(a,b)
*
_addf	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FADD,d2
	trap #sysfp
	rts	

*
* subf(a,b)
*
_subf	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FSUB,d2
	trap #sysfp
	rts	

*
* mulf(a,b)
*
_mulf	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FMUL,d2
	trap #sysfp
	rts	

*
* divf(a,b)
*
_divf	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FDIV,d2
	trap #sysfp
	rts	

*
* maddf(a,b,c)
*
_maddf	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FMUL,d2
	trap #sysfp
	move.l 12(sp),a0
	move.l #FADD,d2
	trap #sysfp
	rts	


_vmgetreg
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),a1

    move.w #FORMAT11,8(a0)
    move.w #(MOV_FP0_IMM>>8)|(MOV_FP0_IMM<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b
    move.l (a0),d0
    swap d0
    move.l d0,(a1)+

    move.w #FORMAT11,8(a0)
    move.w #(MOV_FP1_IMM>>8)|(MOV_FP1_IMM<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b
    move.l (a0),d0
    swap d0
    move.l d0,(a1)+

    move.w #FORMAT11,8(a0)
    move.w #(MOV_FP2_IMM>>8)|(MOV_FP2_IMM<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b
    move.l (a0),d0
    swap d0
    move.l d0,(a1)+

    move.w #FORMAT11,8(a0)
    move.w #(MOV_FP3_IMM>>8)|(MOV_FP3_IMM<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b
    move.l (a0),d0
    swap d0
    move.l d0,(a1)+

    unlk a6
    rts


_vmload0123f
	link a6,#0
	move.l #$7de004,a0
    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP0>>8)|(MOV_IMM_FP0<<8),(a0)
	move.l 8(a6),d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP1>>8)|(MOV_IMM_FP1<<8),(a0)
	move.l 12(a6),d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP2>>8)|(MOV_IMM_FP2<<8),(a0)
	move.l 16(a6),d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP3>>8)|(MOV_IMM_FP3<<8),(a0)
	move.l 20(a6),d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

	unlk a6
	rts

* pointer to x,y,z
_vmload4567f
	move.l 4(sp),a1
	move.l #$7de004,a0
    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP4>>8)|(MOV_IMM_FP4<<8),(a0)
    move.l (a1)+,d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP5>>8)|(MOV_IMM_FP5<<8),(a0)
    move.l (a1)+,d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP6>>8)|(MOV_IMM_FP6<<8),(a0)
    move.l (a1)+,d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

  	rts
*****************EARLY ********
    move.w #FORMAT11,8(a0)
    move.w #(MOV_IMM_FP7>>8)|(MOV_IMM_FP7<<8),(a0)
    move.l (a1)+,d0
    swap d0
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

	rts

_vmdotf
    move.l 4(sp),-(sp)
    bsr _vmload4567f
    lea 4(sp),sp

	move.l #$7de004,a0
    move.w #FORMAT11,8(a0)
    move.w #(MUL_FP0_FP4>>8)|(MUL_FP0_FP4<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MUL_FP1_FP5>>8)|(MUL_FP1_FP5<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MUL_FP2_FP6>>8)|(MUL_FP2_FP6<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(ADD_FP5_FP4>>8)|(ADD_FP5_FP4<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(ADD_FP6_FP4>>8)|(ADD_FP6_FP4<<8),(a0)
    move.l d0,(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b

    move.w #FORMAT11,8(a0)
    move.w #(MOV_FP4_IMM>>8)|(MOV_FP4_IMM<<8),(a0)
    move #32,d1
00
    move.w 4(a0),d0
    dbpl d1,00b
    move.l (a0),d0
	swap d0

	rts


*  NB includes swap on inputs and output

_vmftoi
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
    swap d0
    move.w #FORMAT9,8(a0)
    move.w #$3f42,(a0)
    move.l d0,(a0)+
    move #32,d1
L0
    move.w (a0),d0
    dbpl d1,L0
    move.l -(a0),d0
	swap d0

	unlk a6
	rts

_BADvmmulf
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
	move.l 12(a6),d1
    swap d0
	swap d1
    move.w #FORMAT11,8(a0)
    move.w #12610,(a0)
    move.l d0,(a0)
    move.l d1,(a0)+
    move #32,d1
00
    move.w (a0),d0
    dbpl d1,00b
    swap d0
    move.l d0,d1
    move.l -(a0),d0
	swap d0

* read STATUS after result, does it screw stuff?
* hiword is original status, loword is late read status
    move.w 4(a0),d1
    move.l d1,d0

	unlk a6
	rts

_vmmulf
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
	move.l 12(a6),d1
    swap d0
	swap d1
    move.w #FORMAT11,8(a0)
    move.w #(MUL_IMM_IMM>>8)|(MUL_IMM_IMM<<8),(a0)
    move.l d0,(a0)
    move.l d1,(a0)+
    move #32,d1
00
    move.w (a0),d0
    dbpl d1,00b
    move.l -(a0),d0
	swap d0

	unlk a6
	rts

_vmdivf
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
	move.l 12(a6),d1
    swap d0
	swap d1
    move.w #FORMAT11,8(a0)
    move.w #(DIV_IMM_IMM>>8)|(DIV_IMM_IMM<<8),(a0)
    move.l d0,(a0)
    move.l d1,(a0)+
    move #32,d1
L5
    move.w (a0),d0
    dbpl d1,L5
    move.l -(a0),d0
	swap d0

	unlk a6
	rts

	text
_vmaddf
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
	move.l 12(a6),d1
    swap d0
	swap d1

    move.w #FORMAT11,8(a0)
    move.w #(ADD_IMM_IMM>>8)|(ADD_IMM_IMM<<8),(a0)
    move.l d0,(a0)
    move.l d1,(a0)+
    move #32,d1
L4
    move.w (a0),d0
    dbpl d1,L4
    move.l -(a0),d0
	swap d0

	unlk a6
	rts

_vmsubf
	link a6,#0
	move.l #$7de004,a0
	move.l 8(a6),d0
	move.l 12(a6),d1
    swap d0
	swap d1

    move.w #FORMAT11,8(a0)
    move.w #(SUB_IMM_IMM>>8)|(SUB_IMM_IMM<<8),(a0)
    move.l d0,(a0)
    move.l d1,(a0)+
    move #32,d1
L6
    move.w (a0),d0
    dbpl d1,L6
    move.l -(a0),d0
	swap d0

	unlk a6
	rts

	end