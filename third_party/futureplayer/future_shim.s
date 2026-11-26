; Future Player entry shim (I1503H-C10). Entry table: 0 init, 4 play (per frame), 8 end (bra.w, 4 bytes each).
; The Hippo player expects a LoadSeg seglist (d0 = address of the next-segment long; module data follows it).
; The module file is a one-hunk executable (HUNK_HEADER, HUNK_CODE, HUNK_RELOC32): this shim builds that seglist in place
; and applies the file's own RELOC32 table, then calls the player's init. No second image: nothing is copied.
; In: a0 module file (whole, even address), a1 empty chip sample, a2 volume word, a3 song count word.
; Out: d0 = 0 ok, -1 not a one-hunk Future Player file. Tempo: setTempo calls go to an rts stub (fixed vblank rate).
	bra.w	fs_init
	bra.w	play
	bra.w	end
fs_init
	movem.l	d2-d7/a2-a6,-(sp)
	cmp.l	#$3F3,(a0)		; HUNK_HEADER
	bne.b	.bad
	cmp.l	#$3E9,24(a0)		; HUNK_CODE, one hunk (header table 0..0 is checked by the probe)
	bne.b	.bad
	move.l	28(a0),d2
	and.l	#$3FFFFFFF,d2
	lsl.l	#2,d2			; code bytes
	lea	28(a0),a5		; seglist: this long becomes the next-segment pointer
	lea	4(a5),a6		; segment data
	lea	(a6,d2.l),a4		; first hunk after the code
	clr.l	(a5)
	move.l	a6,d5			; segment base added to every reloc
	cmp.l	#$3EC,(a4)+		; HUNK_RELOC32: count, hunk number, offsets; count 0 ends
	bne.b	.go
.set	move.l	(a4)+,d3
	beq.b	.go
	addq.l	#4,a4
.one	move.l	(a4)+,d4
	lea	(a6,d4.l),a0
	add.l	d5,(a0)
	subq.l	#1,d3
	bne.b	.one
	bra.b	.set
.go	move.l	a5,d0
	moveq	#0,d1			; first subsong
	lea	fs_tempo(pc),a4
	jsr	init
	bra.b	.out
.bad	moveq	#-1,d0
.out	movem.l	(sp)+,d2-d7/a2-a6
	rts
fs_tempo
	rts
	include	"future_player.s"
