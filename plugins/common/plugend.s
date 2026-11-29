; plugend.s - marca el final del codigo del plugin (Resident.rt_EndSkip).
; Se enlaza SIEMPRE el ultimo. SIN PROBAR.
	section	code,code
	xdef	_ml_end
_ml_end:
	dc.w	0
