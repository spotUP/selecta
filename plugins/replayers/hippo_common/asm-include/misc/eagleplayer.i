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
