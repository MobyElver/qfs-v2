/*

Group Members: Raffaele Valentino, Reed Scampoli, & Wilson Chen
Date: 12/11/26

Brief Description: Formats an existing image file. It writes the superblock, 
an empty directory and a FAT with every block free except reserved block 0.


** mkfs_qfs.c -- Format a disk image as a QFS-T (version 2) file system
**
** CSC310 Operating Systems -- QFS-T starter code
**
** Usage:   ./mkfs_qfs <image> [<label>]
**
** The image file must already exist; it is never created, truncated, or
** resized. For example:
**
**     dd if=/dev/zero of=test.img bs=1M count=1
**     ./mkfs_qfs test.img SAMPLE
**
** Formatting (spec, "Operations") writes exactly three things:
**   1. the superblock,
**   2. 8,160 zero bytes over the directory, and
**   3. the FAT: all zeros (every block free), except entry 0, which is
**      0xFFFE because block 0 is reserved.
** Data blocks aren't touched at all -- unlike version 1, a QFS-T data
** block has no flag byte to reset.
**
** Changes from the version 1 mkfs_qfs: the FAT size and block count come
** from qfst_geometry() (provided), the superblock has version 2 and
** fat_blocks, and step 3 writes the FAT instead of a flag byte in every
** block. Steps 1-3 are the TODO below.
*/

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qfst.h"

/* A label is at most 14 characters and contains no spaces. */
static int label_is_valid(const char *label)
{
    return strlen(label) <= QFST_MAX_LABEL && strchr(label, ' ') == NULL;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Usage: %s <image> [<label>]\n", argv[0]);
        return 1;
    }
    const char *label = (argc == 3) ? argv[2] : "";
    if (!label_is_valid(label)) {
        fprintf(stderr, "Error: a label is at most %d characters and has "
                "no spaces\n", QFST_MAX_LABEL);
        return 1;
    }

    /* "rb+": read and write an existing file without truncating it. */
    FILE *fp = fopen(argv[1], "rb+");
    if (fp == NULL) {
        perror(argv[1]);
        return 1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        perror(argv[1]);
        fclose(fp);
        return 1;
    }
    long size = ftell(fp);

    uint16_t B, F, N;
    int rc = qfst_geometry(size, &B, &F, &N);
    if (rc == -EFBIG) {
        fprintf(stderr, "Error: %s is %ld bytes; a QFS-T image is at most "
                "%ld bytes (120 MiB)\n", argv[1], size, QFST_MAX_IMAGE);
        fclose(fp);
        return 1;
    }
    if (rc < 0) {
        fprintf(stderr, "Error: %s is %ld bytes, too small for a QFS-T "
                "image\n", argv[1], size);
        fclose(fp);
        return 1;
    }

    /*
    ** TODO: format the image (spec, "Operations: Format").
    **   1. Build the superblock: fs_type, total_blocks = N,
    **      available_blocks = N - 1 (block 0 is reserved),
    **      bytes_per_block = B, 255 and 255 directory entries,
    **      version = QFST_VERSION, fat_blocks = F, reserved bytes 0, and
    **      the label (memset the struct to 0 first).
    **   2. Write it at offset 0, then 8,160 zero bytes for the directory.
    **   3. Write the FAT at offset 8192: F * B zero bytes, except that
    **      entry 0 is QFST_FAT_RESERVED (0xFFFE, bytes fe ff).
    **   Don't touch any data block. Close the file and check for errors.
    */

    /*
    ** 1. The superblock. memset first so the reserved bytes and the unused
    **    tail of the label are 0, as the spec requires. Block 0 is
    **    reserved, so only N - 1 blocks start out available.
    */
    qfst_superblock super_block;
    memset(&super_block, 0, sizeof(super_block));
    super_block.fs_type              = QFST_MAGIC;
    super_block.total_blocks         = N;
    super_block.available_blocks     = N - 1;
    super_block.bytes_per_block      = B;
    super_block.total_direntries     = QFST_NUM_ENTRIES;
    super_block.available_direntries = QFST_NUM_ENTRIES;    /* all free */
    super_block.version              = QFST_VERSION;
    super_block.fat_blocks           = F;

    /* label_is_valid() guaranteed it fits, leaving room for the NUL. */
    strcpy(super_block.label, label);

    /* 2. The directory: 255 entries of zeros, i.e. all "never used". */
    uint8_t dir[QFST_NUM_ENTRIES * sizeof(qfst_direntry)];
    memset(dir, 0, sizeof(dir));

    /*
    ** 3. The FAT: F blocks of zeros (every block free) except entry 0,
    **    0xFFFE, which marks block 0 as reserved. Entries are 2 bytes,
    **    little-endian, so entry 0 is the bytes fe ff. calloc gives zeros.
    */
    size_t fat_bytes = (size_t)F * B;
    uint8_t *fat = calloc(fat_bytes, 1);
    if (fat == NULL) {
        fprintf(stderr, "Error: out of memory\n");
        fclose(fp);
        return 1;
    }
    fat[0] = QFST_FAT_RESERVED & 0xFF;
    fat[1] = QFST_FAT_RESERVED >> 8;

    /*
    ** Write all three pieces. The && chain stops at the first failure, and
    ** each result is checked: an unchecked fwrite or fseek would let a
    ** half-written image look like a success. The directory follows the
    ** superblock directly, so only the FAT needs a seek. Data blocks are
    ** never touched.
    */
    int ok = fseek(fp, 0, SEEK_SET) == 0
          && fwrite(&super_block, sizeof(super_block), 1, fp) == 1
          && fwrite(dir, sizeof(dir), 1, fp) == 1
          && fseek(fp, QFST_FAT_OFFSET, SEEK_SET) == 0
          && fwrite(fat, fat_bytes, 1, fp) == 1;
    free(fat);

    /* fclose flushes anything still buffered; check it for errors too. */
    if (fclose(fp) != 0)
        ok = 0;
    if (!ok) {
        fprintf(stderr, "Error: %s: can't write the image\n", argv[1]);
        return 1;
    }
    return 0;
}