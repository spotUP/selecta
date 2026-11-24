; PS3M entry shim (I1503H-C7). Entry table: 0 init, 4 end, 8 stop, 12 continue (bra.w, 4 bytes each).
; In: d0 mixing rate, d1 module length, a0 module, a1 volume word (set to 64), a2 song end word, a3 position/length word pair.
; Runs the three calls HippoPlayer makes in order: init1 (AHI off: ahi_use 0), init2 (no Deluxe base), s3init (Paula STEREO).
; Out: d0 = s3init result (negative = error). PS3M is self-driving (own task), no play entry.
	bra.w	shim_init
	bra.w	shim_end
	bra.w	s3stop
	bra.w	s3cont
shim_init
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	d0,sh_rate
	move.l	a0,sh_mod
	move.l	a1,sh_vol
	move.l	a2,sh_over
	move.l	a3,sh_pos
	move.l	d1,d7			; module length for init1
	lea	sh_scr(pc),a0
	lea	4(a0),a1
	lea	8(a0),a2
	lea	12(a0),a3
	lea	16(a0),a4
	moveq	#0,d2			; ahi_use 0 (Paula)
	move.l	sh_rate,d3
	moveq	#0,d4
	moveq	#0,d5
	moveq	#0,d6
	jsr	init1r
	lea	sh_scr(pc),a0
	lea	4(a0),a1
	lea	8(a0),a2
	lea	12(a0),a3
	lea	16(a0),a4
	moveq	#0,d0			; deliPlayer
	moveq	#0,d1			; deliBase
	moveq	#0,d2			; scopeData
	jsr	init2r
	move.l	4.w,a6			; s3init reads ENV via dos.library GetVar: needs a real base
	lea	sh_dosname(pc),a1
	moveq	#36,d0
	jsr	_LVOOpenLibrary(a6)
	move.l	d0,sh_dos
	beq.b	.fail
	move.l	d0,a3			; dosbase
	move.l	sh_rate,d0
	moveq	#0,d1			; vboost
	move.l	sh_mod,d2
	moveq	#STEREO,d3
	moveq	#0,d4
	moveq	#2,d5			; buffer 4096<<2 = 16 KB, as BUFFER above
	move.l	sh_pos,d6
	lea	sh_rts(pc),a5
	move.l	a5,d7			; adjust routine: returns Z set = keep our parameters
	lea	sh_play(pc),a0
	lea	sh_info(pc),a1
	move.l	sh_vol,a2
	move.l	sh_over,a4
	sub.l	a6,a6			; graphics base unused
	pea	sh_rts(pc)		; voluproutine, 4(sp) for s3init
	jsr	s3init
	addq.l	#4,sp
	bra.b	.out
.fail	moveq	#-1,d0
.out	movem.l	(sp)+,d2-d7/a2-a6
	rts
shim_end
	movem.l	d2-d7/a2-a6,-(sp)
	jsr	s3end
	move.l	sh_dos,d0
	beq.b	.nodos
	move.l	d0,a1
	move.l	4.w,a6
	jsr	_LVOCloseLibrary(a6)
	clr.l	sh_dos
.nodos	movem.l	(sp)+,d2-d7/a2-a6
	rts
sh_rts	moveq	#0,d0
	rts
sh_dosname	dc.b	"dos.library",0
	even
sh_rate	dc.l	0
sh_mod	dc.l	0
sh_vol	dc.l	0
sh_over	dc.l	0
sh_pos	dc.l	0
sh_dos	dc.l	0
sh_play	dc.l	0
sh_info	dc.l	0
sh_scr	ds.l	5
	include	"Hippo_PS3M3.s"
