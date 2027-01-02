/* Magic Lantern's loader adds 10 KB of spare room for each section with addresses to fill in. So text, constants and variables go into one here:
 * the module then takes 20 KB less, with the same code. .module_strings keeps its name, the Modules page reads it from the file */
SECTIONS
{
    .text 0 : { *(.text .text.*) *(.rodata) *(.data) }
}
