; plugstart.s - primer codigo de todo plugin (.mlplug).
;
; Si alguien ejecuta el fichero como programa, AmigaOS salta a la primera
; instruccion del primer bloque de codigo: aqui devolvemos error (-1) y
; salimos. Este fichero se enlaza SIEMPRE el primero.
;
; El Resident (la ficha que AmigaOS busca al cargar una biblioteca) esta en
; plugcore.c. SIN PROBAR: ensamblado con vasm (vc lo llama solo por la
; extension .s).
	section	code,code
	moveq	#-1,d0
	rts
