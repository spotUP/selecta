	include	exec/types.i
	include	misc/deliplayer.i
; EaglePlayer EP_PatternInfo layout. The original misc/eagleplayer.i is not in the HippoPlayer tree; field ORDER is
; reconstructed from the comment in patternInfo.i (NumPatts..BPM, then Stripes) plus the fields the replayers write
; (Voices, Convert, Modulo, Pattlength, Speed). Selecta never reads PatternInfo (only the replayer's own PI_Convert
; callback and its own pattern display do), so any consistent layout is sufficient. UNVERIFIED against the original.
	rsreset
PI_NumPatts	rs.w	1
PI_Pattern	rs.w	1
PI_Pattpos	rs.w	1
PI_Songpos	rs.w	1
PI_MaxSongPos	rs.w	1
PI_BPM		rs.w	1
PI_Speed	rs.w	1
PI_Pattlength	rs.w	1
PI_Voices	rs.w	1
PI_Modulo	rs.l	1
PI_Convert	rs.l	1
PI_Stripes	rs.b	0

; EP_UserPatternState (UPS_*): same status, reconstructed from Sonic Arranger_v1.asm uses (word Enabled, Flags, DMACon,
; long Adr / word Len, Per, Vol per voice). Selecta does not read it. UNVERIFIED against the original.
	rsreset
UPS_Enabled	rs.w	1
UPS_Flags	rs.w	1
UPS_DMACon	rs.w	1
UPS_Voice1Adr	rs.l	1
UPS_Voice1Len	rs.w	1
UPS_Voice1Per	rs.w	1
UPS_Voice1Vol	rs.w	1
UPS_Voice2Adr	rs.l	1
UPS_Voice2Len	rs.w	1
UPS_Voice2Per	rs.w	1
UPS_Voice2Vol	rs.w	1
UPS_Voice3Adr	rs.l	1
UPS_Voice3Len	rs.w	1
UPS_Voice3Per	rs.w	1
UPS_Voice3Vol	rs.w	1
UPS_Voice4Adr	rs.l	1
UPS_Voice4Len	rs.w	1
UPS_Voice4Per	rs.w	1
UPS_Voice4Vol	rs.w	1
UPS_SizeOF	rs.b	0

; EPR_* init error codes: any non-zero d0 means failure to the adapter, so the exact values do not matter.
EPR_NotEnoughMem	=	1
EPR_ModuleTooShort	=	2
EPR_ErrorInFile		=	3

; MI_* ModuleInfo tag ids: only the tag table Sonic Arranger_v1.asm:508-519 hands to the EaglePlayer UI uses them;
; Selecta never reads that table, so the values are placeholders (unique, TAG_USER style). UNVERIFIED.
MI_SubSongs		=	$80000001
MI_LoadSize		=	$80000002
MI_Calcsize		=	$80000003
MI_Songsize		=	$80000004
MI_Length		=	$80000005
MI_SamplesSize		=	$80000006
MI_Samples		=	$80000007
MI_SynthSamples		=	$80000008
MI_SpecialInfo		=	$80000009
MI_MaxLength		=	$8000000a
MI_MaxSamples		=	$8000000b
MI_MaxSynthSamples	=	$8000000c

; More MI_* tags used by the batch-B replayers (Dave Lowe, medley, etc). GUESS: placeholder values, never read by Selecta.
MI_SongName		=	$8000000d
MI_AuthorName		=	$8000000e
MI_MaxVoices		=	$8000000f
MI_Voices		=	$80000010
MI_Prefix		=	$80000011
