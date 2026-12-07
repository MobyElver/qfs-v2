/*
** list_information.c -- Print a QFS-T image's superblock and directory
**
** CSC310 Operating Systems -- QFS-T starter code
**
** Usage:   ./list_information <image>
**
** The format is the version 1 format with two more superblock lines
** (Version, FAT blocks) and, when there are any deleted entries, a
** second table listing them. A deleted entry's lost first character is
** shown as '?':
**
**     Label:                  SAMPLE
**     Version:                2
**     Block size:             512 bytes
**     Total blocks:           2024
**     FAT blocks:             8
**     Free blocks:            2020
**     Directory entries:      255
**     Free directory entries: 253
**
**     Name                         Size  Start
**     notes.txt                     510      4
**     a.txt                         600      1
**
**     Deleted                      Size  Start
**     ?est.png                     1256      1
**
** Values are printed as stored in the superblock, and entries in table
** order. An empty file's Start is "-".
*/

#include <stdio.h>
#include <string.h>
#include "qfst.h"
#include <stdbool.h>

/* Print one table row. Start is a string so that it can be "-". */
static void print_row(const qfst_direntry *e)
{
    char name[24], start[8];
    qfst_entry_name(e, name);
    if (e->starting_block == QFST_NO_BLOCK)
        strcpy(start, "-");
    else
        snprintf(start, sizeof(start), "%u", e->starting_block);
    printf("%-22s %10u %6s\n", name, e->file_size, start);
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <image>\n", argv[0]);
        return 1;
    }

    qfst fs;
    int rc = qfst_open(&fs, argv[1], 0);       /* read-only */
    if (rc < 0) {
        fprintf(stderr, "Error: %s: %s\n", argv[1], qfst_strerror(rc));
        return 1;
    }

    char label[sizeof(fs.sb.label) + 1];
    memcpy(label, fs.sb.label, sizeof(fs.sb.label));
    label[sizeof(fs.sb.label)] = '\0';

    /*
    ** TODO: print the listing in exactly the format at the top of this
    ** file (and in the handout).
    **   1. Eight superblock lines, each label padded to 24 columns:
    **      printf("%-24s%s\n", "Label:", label), and so on; Block size
    **      ends in " bytes". Print the values stored in fs.sb.
    **   2. A blank line, the heading "Name  Size  Start" printed with
    **      "%-22s %10s %6s\n", then print_row() for every IN-USE entry
    **      (qfst_read_entry, qfst_entry_in_use), in table order.
    **   3. Only if some entry's first byte is QFST_ENTRY_DELETED: a blank
    **      line, the heading "Deleted  Size  Start", and print_row() for
    **      each deleted entry, in table order. first byte is QFST_ENTRY_DELETED: a blank
    **      line, the heading "Deleted  Size  Start", and print_row() for
    **      each deleted entry, in table order.
    **   Set rc to a negative errno if a read fails.
    */

    qfst_direntry dir[QFST_NUM_ENTRIES];
    bool any_deleted = false;
    for(int i = 0; i < QFST_NUM_ENTRIES && rc == 0; i++){
        rc =  qfst_read_entry(&fs, i, &dir[i]);
        if(rc == 0 && dir[i].filename[0] == (char)QFST_ENTRY_DELETED) any_deleted = true;
    }

    printf("%-24s%s\n", "Label:", fs.sb.label);
    printf("%-24s%s\n", "Version", fs.sb.version);
    printf("%-24s%s\n", "Block size", fs.sb.bytes_per_block);
    printf("%-24s%s\n", "Total blocks:", fs.sb.total_blocks);
    printf("%-24s%s\n", "FAT blocks", fs.sb.fat_blocks);
    printf("%-24s%s\n", "Free blocks:", fs.sb.available_blocks);
    printf("%-24s%s\n", "Directory entries:", fs.sb.total_direntries);
    printf("%-24s%s\n", "Free directory entries:", fs.sb.available_direntries);
    
    (void)print_row;
    printf("%-22s %10s %6s\n", "Name", "Size", "Start");
    for (int i = 0; i < QFST_NUM_ENTRIES; i++) {
        if (qfst_entry_in_use(&dir[i])) {
            print_row(&dir[i]);
        }    
    }
    
    if (any_deleted) {
        printf("%-22s %10s %6s\n", "Deleted", "Size", "Start");
        
        for (int i = 0; i < QFST_NUM_ENTRIES; i++) {
            if ((uint8_t)dir[i].filename[0] == QFST_ENTRY_DELETED) {
                print_row(&dir[i]);
            }
        }
    }

    qfst_close(&fs);
    return 1;

    if (rc < 0)
        fprintf(stderr, "Error: %s: %s\n", argv[1], qfst_strerror(rc));
    qfst_close(&fs);
    return (rc < 0) ? 1 : 0;
}
