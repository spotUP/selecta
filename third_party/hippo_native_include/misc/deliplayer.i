; Selecta stub for DeliTracker misc/deliplayer.i. The original is not in the HippoPlayer tree. vss.s (the only batch-B user)
; references DTP_* tags and dtg_* offsets only inside commented-out lines (vss.s:143-173, 375-867), so nothing needs defining
; for it to assemble. Add definitions here only when an uncommented use appears. NO definitions are guessed.
	IFND	SELECTA_DELIPLAYER_I
SELECTA_DELIPLAYER_I	SET	1
	include	exec/types.i

; I1503H-C3: tags PS3M (Hippo_PS3M3.s) uses for its IT noteplayer mode (lines 1504, 1528, 10614, 10644). The real DeliTracker
; deliplayer.i is not in the HippoPlayer tree and not found on disk. The DeliTracker Developer.eng doc names the tags
; (DTP_Interrupt, DTP_NextPatt, DTP_PrevPatt as FPTR, DTP_NoteStruct as APTR, "private, still under development") but gives
; no numeric values. PS3M only compares these ids against a tag table it reads from a deliPlayer seglist (Hippo_PS3M3.s:10438)
; that Selecta does not supply, so the values only need to be unique. ALL VALUES BELOW ARE GUESSES (not the DeliTracker ones).
	include	utility/tagitem.i
DTP_Base	=	TAG_USER+$4400	; GUESS
DTP_Interrupt	=	DTP_Base+$01	; GUESS
DTP_NextPatt	=	DTP_Base+$02	; GUESS
DTP_PrevPatt	=	DTP_Base+$03	; GUESS
DTP_NoteStruct	=	DTP_Base+$04	; GUESS

; dtg_* DeliBase offsets used by PS3M IT noteplayer mode. GUESS: Selecta supplies its own DeliBase block, offsets only need to be consistent.
dtg_Timer	=	$40	; GUESS (word)
dtg_SetTimer	=	$44	; GUESS (long, callback)
	ENDC
