#ifndef APP_TESTS_FIXTURES_ANI_H
#define APP_TESTS_FIXTURES_ANI_H

#include <stdbool.h>

#include "fixtures_ico.h"

/* --------------------------------------------------------------------------
   fixtures_ani.c - .ani fixtures: a RIFF/ACON container built from the CUR
   bodies fixture_cur_blob() produces.

     | bytes | contents                                   |
     |-------|--------------------------------------------|
     | 0..11 | 'RIFF', total size - 8, 'ACON'             |
     | 12..  | 'anih' + cbSizeof-sized header,            |
     |       | optional 'rate'/'seq' tables of cSteps     |
     |       | DWORDs, then 'fram' LIST of 'icon' chunks  |

    Every frame chunk is a whole cursor resource.
    -------------------------------------------------------------------------- */

typedef struct AniFrameSpec {
    IcoFrameSpec body;      /* the CUR resource of the frame        */
    const char*  fourcc;    /* NULL: 'icon'                         */
    long long    cut;       /* 0: the whole blob; N: keep N bytes   */
    int          type;      /* the CUR header's type; 0: 2          */
} AniFrameSpec;

typedef struct AniSpec {
    int                frames;      /* cFrames                        */
    int                steps;       /* cSteps                         */
    int                jif_rate;    /* jifRate: a step's default hold */
    int                head_size;   /* cbSizeof; 0: 36                */
    int                flags;       /* fl; 0: AF_ICON                 */
    const int*         rate;        /* NULL: no 'rate' chunk          */
    int                rate_count;
    const int*         seq;         /* NULL: no 'seq' chunk           */
    int                seq_count;
    const char*        list_type;   /* NULL: 'ICON'                   */
    bool               no_frames;   /* leave the 'fram' chunk out     */
    const AniFrameSpec* frame;
} AniSpec;

bool fixture_write_ani(const char* name, const AniSpec* spec);

void fixtures_prepare_ani(void);

#endif
