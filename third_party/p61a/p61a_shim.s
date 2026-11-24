; P61A generic wrapper (I1503H-C5). Entries: 0 init, 4 play (per frame), 8 end.
; usecode -1 = every effect compiled in, so any P61A module plays.
usecode	=-1
P61pl=usecode&$400000
split4=0
splitchans=0
visuctrs=0
asmonereport=0
p61system=1
p61exec=1
p61fade=0
channels=4
playflag=0
p61bigjtab=0
opt020=0
p61jump=0
C=0
clraudxdat=0
optjmp=1
oscillo=0
quietstart=0
use1Fx=0
p61cia=0
lev6=1
noshorts=0
dupedec=0
suppF01=1
	bra.w s_init
	bra.w s_play
	bra.w s_end
s_init	sub.l a1,a1
	sub.l a2,a2
	lea s_dma(pc),a4
	moveq #1,d0
	bra.w P61_Init
s_play	lea $dff000,a6
	bra.w P61_Music
s_end	bra.w P61_End
s_dma	dc.l 0
	include "P6112-Play.i"
