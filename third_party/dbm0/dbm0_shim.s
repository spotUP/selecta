; dbm0 entry shim (I1503H-C5). The player's own init wants the module length in d4, which hn_common cannot load
; (its register blocks cover d0-d3 and a0-a5). Entry table: 0 init (length in d1), 4 end, 8 stop/continue toggle.
	bra.w	shim_ini
	bra.w	end
	bra.w	stopcont
shim_ini
	move.l	d1,d4
	bra.w	ini
	include	"DBM0player_v2.16.s"
