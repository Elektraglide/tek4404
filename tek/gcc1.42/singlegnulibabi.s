* Subroutines needed by GCC output code on some machines.  
* Uniflex returns double as pointer in a0, so convert to d0,d1 

	name singlegnulibabi.s

	lib sysdef
	lib sysfloat

	bss
_returnaddr	rab 4

    text

    global _uniflex_atof
_uniflex_atof
	move.l (sp)+,_returnaddr
    jsr _atof
    move.l (a0),d0
    move.l 4(a0),d1
	move.l _returnaddr,-(sp)
    rts

    global ___divdf3
___divdf3
	move.l 4(sp),d0
	move.l 8(sp),d1
	move.l 12(sp),a0
	move.l 16(sp),a1
	move.l #FDDIV,d2
	trap #sysfp
	rts

    global ___muldf3
___muldf3
	move.l 4(sp),d0
	move.l 8(sp),d1
	move.l 12(sp),a0
	move.l 16(sp),a1
	move.l #FDMUL,d2
	trap #sysfp
	rts

    global ___negdf2
___negdf2
	move.l 4(sp),d0
	move.l 8(sp),d1
	move.l #FDNEG,d2
	trap #sysfp
	rts

    global ___adddf3
___adddf3
	move.l 4(sp),d0
	move.l 8(sp),d1
	move.l 12(sp),a0
	move.l 16(sp),a1
	move.l #FDADD,d2
	trap #sysfp
	rts	

    global ___subdf3
___subdf3
	move.l 4(sp),d0
	move.l 8(sp),d1
	move.l 12(sp),a0
	move.l 16(sp),a1
	move.l #FDSUB,d2
	trap #sysfp
	rts

    global ___floatsidf
___floatsidf
	move.l (sp)+,_returnaddr
    jsr ___uniflex_floatsidf
    move.l (a0),d0
    move.l 4(a0),d1
	move.l _returnaddr,-(sp)
    rts

    global ___floatunsidf
___floatunsidf
	move.l (sp)+,_returnaddr
    jsr ___uniflex_floatunsidf
    move.l (a0),d0
    move.l 4(a0),d1
	move.l _returnaddr,-(sp)
    rts

    global ___extendsfdf2
___extendsfdf2
	move.l (sp)+,_returnaddr
    jsr ___uniflex_extendsfdf2
    move.l (a0),d0
    move.l 4(a0),d1
	move.l _returnaddr,-(sp)
    rts

*
* single precision traps for gcc float handling
*
	global ___addsf3
	global ___negsf2
	global ___subsf3
	global ___cmpsf2
	global ___mulsf3
	global ___divsf3

*
* addf(a,b)
*
___addsf3	
	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FADD,d2
	trap #sysfp
	rts	

*
* negf(a)
*
___negsf2	
	move.l 4(sp),d0
	move.l #FNEG,d2
	trap #sysfp
	rts

*
* subf(a,b)
*
___subsf3	
	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FSUB,d2
	trap #sysfp
	rts	

*
* cmpf(a,b)
*
___cmpsf2	
	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FCMP,d2
	trap #sysfp
* ccr => +1,0,-1
	rts	

*
* mulf(a,b)
*
___mulsf3	
	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FMUL,d2
	trap #sysfp
	rts	

*
* divf(a,b)
*
___divsf3	
	move.l 4(sp),d0
	move.l 8(sp),a0
	move.l #FDIV,d2
	trap #sysfp
	rts	

	end