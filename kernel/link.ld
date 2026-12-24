ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
 . = 0x100000;
 .text : { *(.entry) *(.text*) } :text
 .rodata : { *(.rodata*) *root.o(.data) *consolefont.o(.data) *unicodefont.o(.data) *installmbr.o(.data) *installboot.o(.data) } :text
 . = ALIGN(4096); readonly_end = .;
 .data : { data_start = .; *(.data*) } :data
image_end = .;
 .bss ALIGN(4096) (NOLOAD) : { bstart = .; *(.bss*) *(COMMON) pristine = .; . += SIZEOF(.data); . = ALIGN(4096); bend = .; } :data
 /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
