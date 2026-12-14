

all: main.r timing.r
	cc +vo=timing main.r timing.r +l=graphics

timing.r:	timing.s
	asm +euo=timing.r timing.s

