/*
 * This software is released under GPL. If you don't know what that is
 * immediately point your webbrowser to  http://www.gnu.org and read
 * all about it.
 *
 * The short version: You can modify the sources for your own purposes
 * but you must include the new sources if you distribute a derived work.
 *
 * (C) 2002, 2003, 2004, 2005, 2006 Jens M Andreasen <ja@linux.nu>
 *     2009 James Morris <james@jwm-art.net>
 *
 *
 *
 *    (
 *     )
 *   c[]
 *
 *
 */
#include "stateio.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

static char* userpatch_name = 0;

static int patch_fd = -1;

static char*
get_patchname(const char* path, const char* patch) {
    if (!patch) {
        fprintf(stderr,"patch file name error\n");
        return 0;
    }

    int pathlen = 0;
    char glue = 0;

    if (path) {
        pathlen = strlen(path);
        if (pathlen > 0)
            if (path[pathlen - 1] != '/' && *patch !='/')
                glue = 1;
    }

    int   patchlen = strlen(patch);
    char* patchname = malloc(pathlen + glue + patchlen + 1);

    if (!patchname) {
        fprintf(stderr, "memory error for patch name and path\n");
        return 0;
    }

    char *ptr = patchname;
    if (path && pathlen > 0)  /* Finding 7: guard against NULL path */
        strcpy(patchname, path);
    else
        patchname[0] = '\0';
    ptr += pathlen;

    if (glue)
        *ptr++ = '/';

    strcpy(ptr, patch);
    return patchname;
}


void load_state(Mx44state * mx44,
                const char* load_from,
                const char* save_to) {
    char* pname = 0;
    const char* home = getenv("HOME");

    const char* patches[][2] = {
        {   0,          0,              },
        {   0,          0,              },
        {   home,       ".mx44patch"    },
        {   home,       ".mx44patch"    },
        {   "",         "mx44patch"     },
        {   "",         "mx41patch"     },
        {   DATADIR,    "mx44patch"     },
        {   0,          0               }
    };

    int p = 2; /* skips first two  patch entries  to make *
                * .mx44patch default save to, followed by *
                * .mx44patch default load from, unless... */

    int saveto = p;

    if (load_from) {
        --p;
        patches[p][0] = "";
        patches[p][1] = load_from;
    }

    if (save_to) {
        saveto = --p;
        patches[p][0] = "";
        patches[p][1] = save_to;
    }

    int fd = -1;

    while (patches[p][0]) {
        pname = get_patchname(patches[p][0], patches[p][1]);
        if (pname) {
            if (saveto == p) {
                userpatch_name = strdup(pname);
                ++p;
                continue;
            }

            if ((fd = open(pname, O_RDONLY)) > -1)
                break;

            fprintf(stderr, "error opening: %s : %s\n",
                    pname, strerror(errno));
            free(pname);
        }
        ++p;
    }

    if (fd > -1) {
        ssize_t r1 = read(fd, mx44->patch,    sizeof(mx44->patch));
        ssize_t r2 = read(fd, mx44->tmpPatch, sizeof(mx44->tmpPatch));
        ssize_t r3 = read(fd, mx44->patchNo,  sizeof(mx44->patchNo));
        ssize_t r4 = read(fd, mx44->monomode, sizeof(mx44->monomode));
        ssize_t r5 = read(fd, mx44->shruti,   sizeof(mx44->shruti));
        ssize_t r6 = read(fd, &mx44->temperament, sizeof(mx44->temperament));

        if (r1 == (ssize_t)sizeof(mx44->patch) &&
                r2 == (ssize_t)sizeof(mx44->tmpPatch) &&
                r3 == (ssize_t)sizeof(mx44->patchNo) &&
                r4 == (ssize_t)sizeof(mx44->monomode) &&
                r5 == (ssize_t)sizeof(mx44->shruti) &&
                r6 == (ssize_t)sizeof(mx44->temperament))
            printf("patch data loaded from: %s\n", pname);
        else
            fprintf(stderr, "Data error reading: %s: %s\n",
                    strerror(errno), pname);

        /* Finding 5: validate index-bearing fields from untrusted patch file */
        if (mx44->temperament > 7) mx44->temperament = 0;
        for (int _i = 0; _i < MIDICHANNELS; _i++)
            if ((unsigned char)mx44->patchNo[_i] > 127) mx44->patchNo[_i] = 0;
        for (int _i = 0; _i < 12; _i++)
            mx44->shruti[_i] &= 1;

        /* Finding 6: ensure all patch names are null-terminated */
        for (int _i = 0; _i < 128; _i++)
            mx44->patch[_i].name[sizeof(mx44->patch[_i].name) - 1] = '\0';
        for (int _i = 0; _i < MIDICHANNELS; _i++)
            mx44->tmpPatch[_i].name[sizeof(mx44->tmpPatch[_i].name) - 1] = '\0';

        close(fd);
        free(pname);
    }

    if (!userpatch_name) {
        fprintf(stderr, "user patch name could not be formed.\n"
                        "patches will not be saved :-/\n");
        return;
    }

    patch_fd = open(userpatch_name, O_RDWR | O_CREAT, 0666);

    if (patch_fd > -1)
        printf("patches will be saved to %s\n", userpatch_name);
    else
        fprintf(stderr, "error opening patch for writing: %s : %s.\n"
                        "patches will not be saved :-(\n",
                userpatch_name, strerror(errno));
}


const char* get_patch_filename(void) {
    return userpatch_name;
}

void save_state(Mx44state * mx44) {
    puts("\n");

    if (!userpatch_name || patch_fd < 0)
        return;

    lseek(patch_fd, 0, SEEK_SET);
    ssize_t w1 = write(patch_fd, mx44->patch,        sizeof(mx44->patch));
    ssize_t w2 = write(patch_fd, mx44->tmpPatch,     sizeof(mx44->tmpPatch));
    ssize_t w3 = write(patch_fd, mx44->patchNo,      sizeof(mx44->patchNo));
    ssize_t w4 = write(patch_fd, mx44->monomode,     sizeof(mx44->monomode));
    ssize_t w5 = write(patch_fd, mx44->shruti,       sizeof(mx44->shruti));
    ssize_t w6 = write(patch_fd, &mx44->temperament, sizeof(mx44->temperament));
    if (w1 < 0 || w2 < 0 || w3 < 0 || w4 < 0 || w5 < 0 || w6 < 0) {
        fprintf(stderr, "error during patch write: %s\n", strerror(errno));
    } else {
        size_t count = (size_t)w1 + (size_t)w2 + (size_t)w3
                       + (size_t)w4 + (size_t)w5 + (size_t)w6;
        if (count == sizeof(mx44->patch)
                + sizeof(mx44->tmpPatch)
                + sizeof(mx44->patchNo)
                + sizeof(mx44->monomode)
                + sizeof(mx44->shruti)
                + sizeof(mx44->temperament))
            printf("patch data saved to %s\n", userpatch_name);
        else
            fprintf(stderr, "error saving patch data :-|\n");
    }

    fprintf(stderr,"Thankyou for using Mx44!\n");
    free(userpatch_name);
    userpatch_name = NULL;
    close(patch_fd);
    patch_fd = -1;
}
