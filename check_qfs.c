/*

Group Members: Raffaele Valentino, Reed Scampoli, & Wilson Chen
Date: 12/11/26

Brief Description: Read-only consistency checker.
It prints one tagged line per problem (SUPERBLOCK, FAT, DIRECTORY, 
CHAIN, CROSSLINK, LOST, COUNT) and exits 0, 1 or 2.


** check_qfs.c -- Check a QFS-T image for consistency (like fsck)
**
** CSC310 Operating Systems -- QFS-T starter code
**
** Usage:   ./check_qfs <image>
**
** Tests every rule in the spec's "Consistency" section and prints one line
** per problem found, starting with a tag that says which kind it is:
**
**     SUPERBLOCK   a superblock field disagrees with the image size
**     FAT          a FAT entry holds a value it can't hold (bad pointer)
**     DIRECTORY    an invalid or duplicate name, or a damaged unused entry
**     CHAIN        a file's chain is wrong: bad block, free block, loop,
**                  or a length that doesn't match the file's size
**     CROSSLINK    two files' chains share a block
**     LOST         blocks in use that belong to no file ("lost clusters")
**     COUNT        available_blocks or available_direntries is wrong
**
** The last line is "No problems found" or "<n> problem(s) found".
** Exit status: 0 = consistent, 1 = problems found, 2 = couldn't check.
**
** PROVIDED: reading the superblock, FAT, and directory yourself (not
** through qfst_open, which refuses damaged images), choosing a usable
** geometry, report(), the owner[] array, the summary line, and the exit
** status. YOURS: the five TODO sections, one per group of checks.
**
** check_qfs never changes the image: it opens it read-only. It also can't
** use qfst_open() from the library, because qfst_open() refuses images
** whose superblock is damaged -- exactly the images check_qfs must
** examine. So it reads the superblock, FAT, and directory itself.
*/

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qfst.h"

static int problems = 0;

/*
** Report one problem, printf-style, with the tag first. The format
** attribute lets gcc check the arguments as it does for printf.
*/
__attribute__((format(printf, 2, 3)))
static void report(const char *tag, const char *fmt, ...)
{
    va_list ap;
    printf("%s: ", tag);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    problems++;
}

/* Copy an entry's name into out[24], with non-printable bytes as '?'. */
static void show_name(const qfst_direntry *e, char out[24])
{
    for (size_t k = 0; k < sizeof(e->filename); k++) {
        unsigned char c = (unsigned char)e->filename[k];
        out[k] = (c >= 0x20 && c <= 0x7E) ? (char)c : '?';
        if (c == '\0') {                /* the name ends at the first NUL */
            out[k] = '\0';
            return;
        }
    }
    out[sizeof(e->filename)] = '\0';
}

/* Is `b` a legal next-block value: a real block other than block 0? */
static int valid_block(uint32_t b, uint32_t N)
{
    return b >= 1 && b < N;
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <image>\n", argv[0]);
        return 2;
    }
    FILE *fp = fopen(argv[1], "rb");
    if (fp == NULL) {
        perror(argv[1]);
        return 2;
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);

    /* ---------------- 1. Superblock ---------------- */
    qfst_superblock sb;
    if (fseek(fp, 0, SEEK_SET) != 0 || fread(&sb, sizeof(sb), 1, fp) != 1 ||
        sb.fs_type != QFST_MAGIC) {
        fprintf(stderr, "Error: %s is not a QFS image\n", argv[1]);
        fclose(fp);
        return 2;
    }
    if (sb.version != QFST_VERSION) {
        fprintf(stderr, "Error: %s is QFS version %u, not 2\n", argv[1],
                sb.version);
        fclose(fp);
        return 2;
    }

    uint16_t eB, eF, eN;                   /* expected from the size */
    int geom_ok = (qfst_geometry(size, &eB, &eF, &eN) == 0);
    /*
    ** SUPERBLOCK: the geometry fields are all computable from the image
    ** size alone (spec, "Block Size, FAT Size, and Block Count"), so each
    ** one that disagrees is reported separately. If the size isn't a legal
    ** QFS-T size there is nothing to compare against.
    */
    if (!geom_ok) {
        report("SUPERBLOCK", "image size %ld is not a legal QFS-T size",
               size);
    } else {
        if (sb.bytes_per_block != eB)
            report("SUPERBLOCK", "bytes_per_block is %u, expected %u",
                   sb.bytes_per_block, eB);
        if (sb.fat_blocks != eF)
            report("SUPERBLOCK", "fat_blocks is %u, expected %u",
                   sb.fat_blocks, eF);
        if (sb.total_blocks != eN)
            report("SUPERBLOCK", "total_blocks is %u, expected %u",
                   sb.total_blocks, eN);
    }
    if (sb.total_direntries != QFST_NUM_ENTRIES)
        report("SUPERBLOCK", "total_direntries is %u, expected %d",
               sb.total_direntries, QFST_NUM_ENTRIES);

    /*
    ** Decide which geometry to check the rest with. Use the superblock's
    ** if it is usable (legal block size, FAT and data fit in the file);
    ** otherwise fall back to the values computed from the image size.
    */
    uint32_t B = sb.bytes_per_block, F = sb.fat_blocks, N = sb.total_blocks;
    int usable = (B == 512 || B == 1024 || B == 2048) && F > 0 && N >= 2 &&
                 N <= F * B / 2 &&
                 QFST_FAT_OFFSET + (long)(F + N) * B <= size;
    if (!usable) {
        if (!geom_ok) {
            printf("%d problem(s) found\n", problems);
            fclose(fp);
            return 1;                       /* nothing more can be checked */
        }
        B = eB;
        F = eF;
        N = eN;
        printf("(checking the rest using the geometry computed from the "
               "image size)\n");
    }

    /* ---------------- 2. FAT values ---------------- */
    uint32_t fat_entries = F * B / 2;
    uint16_t *fat = malloc((size_t)F * B);
    if (fat == NULL || fseek(fp, QFST_FAT_OFFSET, SEEK_SET) != 0 ||
        fread(fat, B, F, fp) != F) {
        fprintf(stderr, "Error: can't read the FAT\n");
        free(fat);
        fclose(fp);
        return 2;
    }

    /*
    ** FAT: entry 0 is the reserved marker; entries 1 .. N-1 hold free,
    ** end-of-chain, or the number of a real block; entries past N have no
    ** block to describe and must stay 0.
    */
    if (fat[0] != QFST_FAT_RESERVED)
        report("FAT", "entry 0 is 0x%04X, expected 0x%04X", fat[0],
               QFST_FAT_RESERVED);
    for (uint32_t b = 1; b < N; b++)
        if (fat[b] != QFST_FAT_FREE && fat[b] != QFST_FAT_END &&
            !valid_block(fat[b], N))
            report("FAT", "entry %u holds 0x%04X, which is not a block",
                   b, fat[b]);
    for (uint32_t b = N; b < fat_entries; b++)
        if (fat[b] != 0)
            report("FAT", "entry %u is 0x%04X but there is no block %u",
                   b, fat[b], b);

    /* ---------------- 6. Directory names ---------------- */
    qfst_direntry dir[QFST_NUM_ENTRIES];
    if (fseek(fp, QFST_DIR_OFFSET, SEEK_SET) != 0 ||
        fread(dir, sizeof(qfst_direntry), QFST_NUM_ENTRIES, fp) !=
            QFST_NUM_ENTRIES) {
        fprintf(stderr, "Error: can't read the directory\n");
        free(fat);
        fclose(fp);
        return 2;
    }

    int in_use[QFST_NUM_ENTRIES];
    uint32_t free_entries = 0;
    for (int i = 0; i < QFST_NUM_ENTRIES; i++) {
        const qfst_direntry *e = &dir[i];
        unsigned char first = (unsigned char)e->filename[0];
        in_use[i] = 0;
        if (first == QFST_ENTRY_UNUSED) {
            free_entries++;
            /* A never-used entry must be all zeros, as mkfs left it. */
            static const qfst_direntry zero_entry;
            if (memcmp(e, &zero_entry, sizeof(*e)) != 0)
                report("DIRECTORY", "entry %d is never used but not all "
                       "zero", i);
            continue;
        }
        if (first == QFST_ENTRY_DELETED) {
            free_entries++;
            continue;
        }
        in_use[i] = 1;

        /*
        ** The name must end in a NUL within its 23 bytes (otherwise it
        ** can't be treated as a string at all) and follow the naming
        ** rules. Names are shown with show_name() so that a control
        ** character can't mess up the report.
        */
        char shown[24];
        show_name(e, shown);
        if (memchr(e->filename, '\0', sizeof(e->filename)) == NULL)
            report("DIRECTORY", "entry %d: name \"%s\" has no terminating "
                   "NUL", i, shown);
        else if (!qfst_name_valid(e->filename))
            report("DIRECTORY", "entry %d: \"%s\" is not a valid name", i,
                   shown);

        /* A duplicate: the same name as an earlier in-use entry. */
        for (int j = 0; j < i; j++)
            if (in_use[j] && strncmp(dir[j].filename, e->filename,
                                     sizeof(e->filename)) == 0) {
                report("DIRECTORY", "entry %d: \"%s\" duplicates entry %d",
                       i, shown, j);
                break;                  /* one report per duplicate */
            }
    }

    /* ---------------- 3 and 4. Chains and ownership ---------------- */
    /*
    ** owner[b] is the index of the entry whose chain includes block b,
    ** or -1. Walking each chain fills it in; a block that already has a
    ** different owner is cross-linked.
    */
    int *owner = malloc(N * sizeof(int));
    if (owner == NULL) {
        perror("malloc");
        free(fat);
        fclose(fp);
        return 2;
    }
    for (uint32_t b = 0; b < N; b++)
        owner[b] = -1;

    /*
    ** For each file, walk exactly n = ceil(file_size / B) steps from its
    ** starting block, the way qfst_chain does, but report each problem
    ** instead of just failing, and stop at the first one: past a broken
    ** link there is no next block to follow.
    */
    for (int i = 0; i < QFST_NUM_ENTRIES; i++) {
        if (!in_use[i])
            continue;
        const qfst_direntry *e = &dir[i];
        char shown[24];
        show_name(e, shown);
        uint32_t n = e->file_size / B + (e->file_size % B != 0);

        /* An empty file owns no blocks and must say so: start = 0xFFFF. */
        if (n == 0) {
            if (e->starting_block != QFST_NO_BLOCK)
                report("CHAIN", "entry %d \"%s\": empty file has starting "
                       "block %u, expected 0xFFFF", i, shown,
                       e->starting_block);
            continue;
        }

        uint32_t b = e->starting_block;
        for (uint32_t step = 0; step < n; step++) {
            if (!valid_block(b, N)) {
                report("CHAIN", "entry %d \"%s\": block %u at step %u of %u "
                       "is not a valid block", i, shown, b, step + 1, n);
                break;
            }
            if (fat[b] == QFST_FAT_FREE) {
                report("CHAIN", "entry %d \"%s\": block %u is marked free",
                       i, shown, b);
                break;
            }
            if (owner[b] == i) {
                report("CHAIN", "entry %d \"%s\": chain loops back to "
                       "block %u", i, shown, b);
                break;
            }
            if (owner[b] >= 0)          /* keep walking: it's only shared */
                report("CROSSLINK", "block %u belongs to both entry %d and "
                       "entry %d", b, owner[b], i);
            owner[b] = i;

            /* The chain must end exactly here, at step n, and not before. */
            uint32_t next = fat[b];
            if ((step + 1 == n) != (next == QFST_FAT_END)) {
                report("CHAIN", "entry %d \"%s\": chain is %s than the size "
                       "%u needs (%u blocks)", i, shown,
                       next == QFST_FAT_END ? "shorter" : "longer",
                       e->file_size, n);
                break;
            }
            b = next;
        }
    }

    /*
    ** Count free blocks, and the blocks marked in use that no file's chain
    ** reached ("lost"). One LOST line gives the count and the first few.
    */
    uint32_t free_blocks = 0, lost = 0, first_lost[5];
    for (uint32_t b = 1; b < N; b++) {
        if (fat[b] == QFST_FAT_FREE)
            free_blocks++;
        else if (owner[b] < 0) {
            if (lost < 5)
                first_lost[lost] = b;
            lost++;
        }
    }
    if (lost > 0) {
        char list[64] = "";
        for (uint32_t k = 0; k < lost && k < 5; k++)
            snprintf(list + strlen(list), sizeof(list) - strlen(list),
                     "%s%u", k ? ", " : "", first_lost[k]);
        report("LOST", "%u block(s) are in use but belong to no file "
               "(%s%s)", lost, list, lost > 5 ? ", ..." : "");
    }

    /* COUNT: the stored counts must match what the image really holds. */
    if (sb.available_blocks != free_blocks)
        report("COUNT", "available_blocks is %u but %u blocks are free",
               sb.available_blocks, free_blocks);
    if (sb.available_direntries != free_entries)
        report("COUNT", "available_direntries is %u but %u entries are "
               "free", sb.available_direntries, free_entries);

    if (problems == 0)
        printf("No problems found\n");
    else
        printf("%d problem(s) found\n", problems);

    free(owner);
    free(fat);
    fclose(fp);
    return problems ? 1 : 0;
}