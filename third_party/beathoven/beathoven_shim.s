; Beathoven shim (I1503H-C11): the song file is a hunk executable that carries its own player (a table at hunk code +$20,
; ID 'BEATHOVEN'). Hippo's beathoven.s only relocates the hunk and calls the table, so this shim does the same behind the
; hn_common entry table: init 0 (a0 module, relocates in place), play 4, end 8. Reloc loop after HippoPlayer-68k
; code/pl/beathoven.s (MIT); the rest is written for Selecta. Position independent; the module pointer lives at modptr.
BEAT_PLAY = 16
BEAT_INIT = 20
BEAT_END = 28
BEAT_OPT_INIT = 32

	bra.w	init
	bra.w	play
	bra.w	end

init:
	movem.l	d2/a6,-(sp)
	lea	modptr(pc),a1
	move.l	a0,(a1)
	lea	28(a0),a0
	move.l	(a0)+,d2
	lsl.l	#2,d2
	move.l	a0,a1
	move.l	a0,d1
	lea	4(a0,d2.l),a0
	move.l	(a0)+,d2
	subq.l	#1,d2
	bmi.b	.done
	addq.w	#4,a0
.rel:	move.l	(a0)+,d0
	add.l	d1,(a1,d0.l)
	dbf	d2,.rel
.done:	move.l	4.w,a6
	jsr	-636(a6)		; CacheClearU: the relocated module is code
	bsr.b	table
	move.l	BEAT_INIT(a0),a1
	moveq	#0,d0
	jsr	(a1)
	bsr.b	table
	move.l	BEAT_OPT_INIT(a0),d0
	beq.b	.noopt
	move.l	d0,a1
	jsr	(a1)
.noopt:	moveq	#0,d0
	movem.l	(sp)+,d2/a6
	rts

play:	movem.l	d2-d7/a2-a6,-(sp)
	bsr.b	table
	move.l	BEAT_PLAY(a0),a1
	moveq	#0,d0
	jsr	(a1)
	movem.l	(sp)+,d2-d7/a2-a6
	rts

end:	movem.l	d2-d7/a2-a6,-(sp)
	bsr.b	table
	move.l	BEAT_END(a0),d0
	beq.b	.none
	move.l	d0,a1
	jsr	(a1)
.none:	movem.l	(sp)+,d2-d7/a2-a6
	rts

table:	move.l	modptr(pc),a0
	lea	$20(a0),a0
	rts

modptr:	dc.l	0
