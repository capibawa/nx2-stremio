/* Files that are part of the program. */
	.section .rodata
	.global empty_disk, empty_disk_end
empty_disk:
	.incbin EMPTY_DISK
empty_disk_end:
/* The start screen's font (overlay.c). */
	.global start_medium, start_medium_end, start_regular, start_regular_end
start_medium:
	.incbin START_FONT_MEDIUM
start_medium_end:
start_regular:
	.incbin START_FONT_REGULAR
start_regular_end:
