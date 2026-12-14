	lib sysdef
	lib sysdisplay

sysdisplay	equ 13

	global _testnop
	global _testrr
	global _testrm
	global _testmm
	global _testrm32
	global _testmm32


	text
	move #0,d0
	sys term

*
* testnop(dst, src, count)
*
_testnop	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
1
	move.w #32767,d4

2
	nop
	dbra d4,2b
	
	dbra d3,1b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts

*
* testrr(dst, src, count)
*
_testrr	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
1
	move.w #32767,d4

2
	move.l d0,d1
	dbra d4,2b
	
	dbra d3,1b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts



*
* testrm(dst, src, count)
*
_testrm	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
1
	move.w #32767,d4

2
	move.b d0,(a5)
	dbra d4,2b
	
	dbra d3,1b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts



*
* testmm(dst, src, count)
*
_testmm	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
1
	move.w #32767,d4

2
	move.b (a4),(a5)
	dbra d4,2b
	
	dbra d3,1b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts

*
* testrm32(dst, src, count)
*
_testrm32	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
3
	move.w #32767,d4

4
	move.b d0,_address32
	dbra d4,4b
	
	dbra d3,3b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts

*
* testmm32(dst, src, count)
*
_testmm32	link a6,#0
*	movem.l d3-d4/a3-a5,-(sp)

	move.l 8(a6),a5		; dest vec3 ptr
	move.l 12(a6),a3	; src vec3 ptr
	move.l 16(a6),d3	; count

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	move.l d0,d1
3
	move.w #32767,d4

4
	move.b (a3),_address32
	dbra d4,4b
	
	dbra d3,3b

	move.l #getMillisecondTime,d0
	trap #sysdisplay
	sub.l d1,d0

	movem.l (sp)+,d3-d4/a3-a5
	unlk a6
	rts

	data
values	fcb "helloworld",0

	end
