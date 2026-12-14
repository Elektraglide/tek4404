	lib sysfloat

	global _FsetStat

_FsetStat link a6,#0
	move.l 8(a6),d0
	move.l #FsetStat,d2
	trap #12
	unlk a6
	rts


