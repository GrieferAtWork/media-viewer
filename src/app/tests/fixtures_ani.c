#include "../definc.h"
//

#include "fixtures_ani.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
    | bytes | contents                                             |
    |-------|------------------------------------------------------|
    | 0..11 | 'RIFF', container size - 8, 'ACON'                  |
    | 12..  | 'anih' + a cbSizeof-sized header, optional 'rate'   |
    |       | and 'seq ' tables of cSteps DWORDs, then a LIST      |
    |       | chunk typed 'fram' with one chunk per frame          |

   Every frame chunk is a whole cursor resource built by fixture_cur_blob.
   -------------------------------------------------------------------------- */

static void put32(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
    p[2] = (unsigned char)((v >> 16) & 0xFFu);
    p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static void put_chunk(unsigned char* p, const char* fourcc, size_t data_len)
{
    memcpy(p, fourcc, 4);
    put32(p + 4, (unsigned)data_len);
}

bool fixture_write_ani(const char* name, const AniSpec* spec)
{
    if (!spec) return false;

    int head_size = spec->head_size ? spec->head_size : 36;
    int chunks = spec->no_frames ? 0 : spec->frames;
    int slots = chunks > 0 ? chunks : 1;

    unsigned char** blob = (unsigned char**)calloc((size_t)slots, sizeof(unsigned char*));
    size_t* blen = (size_t*)calloc((size_t)slots, sizeof(size_t));
    if (!blob || !blen) { free(blob); free(blen); return false; }

    for (int i = 0; i < chunks; ++i) {
        unsigned char* b = NULL;
        size_t n = 0;
        if (!fixture_cur_blob(&spec->frame[i].body,
                              spec->frame[i].type ? spec->frame[i].type : 2, &b, &n)) {
            for (int k = 0; k < i; ++k) free(blob[k]);
            free(blob); free(blen);
            return false;
        }
        if (spec->frame[i].cut > 0 && (size_t)spec->frame[i].cut < n) n = (size_t)spec->frame[i].cut;
        blob[i] = b;
        blen[i] = n;
    }

    size_t list_size = 4;                        /* the 'fram' list type */
    for (int i = 0; i < chunks; ++i) list_size += 8 + blen[i];

    size_t total = 12 + 8 + (size_t)head_size;
    if (spec->rate) total += 8 + (size_t)spec->rate_count * 4;
    if (spec->seq)  total += 8 + (size_t)spec->seq_count * 4;
    if (!spec->no_frames) total += 8 + list_size;

    unsigned char* file = (unsigned char*)calloc(total, 1);
    if (!file) {
        for (int i = 0; i < chunks; ++i) free(blob[i]);
        free(blob); free(blen);
        return false;
    }

    size_t at = 0;
    memcpy(file + at, "RIFF", 4);
    put32(file + at + 4, (unsigned)(total - 8));
    memcpy(file + at + 8, "ACON", 4);
    at += 12;

    /* 'anih': the header fields, cut or padded to the declared chunk size. */
    unsigned char anih[36];
    memset(anih, 0, sizeof anih);
    put32(anih + 0,  (unsigned)head_size);
    put32(anih + 4,  (unsigned)spec->frames);
    put32(anih + 8,  (unsigned)spec->steps);
    put32(anih + 32, (unsigned)spec->flags);                            /* fl */
    put32(anih + 28, (unsigned)spec->jif_rate);

    put_chunk(file + at, "anih", (size_t)head_size);
    at += 8;
    memcpy(file + at, anih, (size_t)head_size < 36 ? (size_t)head_size : 36);
    at += (size_t)head_size;

    if (spec->rate) {
        put_chunk(file + at, "rate", (size_t)spec->rate_count * 4);
        at += 8;
        for (int i = 0; i < spec->rate_count; ++i)
            put32(file + at + (size_t)i * 4, (unsigned)spec->rate[i]);
        at += (size_t)spec->rate_count * 4;
    }

    if (spec->seq) {
        put_chunk(file + at, "seq ", (size_t)spec->seq_count * 4);
        at += 8;
        for (int i = 0; i < spec->seq_count; ++i)
            put32(file + at + (size_t)i * 4, (unsigned)spec->seq[i]);
        at += (size_t)spec->seq_count * 4;
    }

    if (!spec->no_frames) {
        put_chunk(file + at, "LIST", list_size);
        at += 8;
        memcpy(file + at, spec->list_type ? spec->list_type : "fram", 4);
        at += 4;

        for (int i = 0; i < chunks; ++i) {
            const char* fourcc = spec->frame[i].fourcc ? spec->frame[i].fourcc : "icon";
            put_chunk(file + at, fourcc, blen[i]);
            at += 8;
            memcpy(file + at, blob[i], blen[i]);
            at += blen[i];
        }
    }

    bool ok = fixture_write_raw(name, file, total);

    free(file);
    for (int i = 0; i < chunks; ++i) free(blob[i]);
    free(blob);
    free(blen);
    return ok;
}

static const AniFrameSpec ani_spin[3] = {
    { { 24, 24, 32, 11, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 24, 24, 32, 12, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 24, 24, 32, 13, true, 0, 0, -1 }, NULL, 0, 0 }
};
static const AniFrameSpec ani_four[4] = {
    { { 24, 24, 32, 11, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 24, 24, 32, 12, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 24, 24, 32, 13, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 24, 24, 32, 14, true, 0, 0, -1 }, NULL, 0, 0 }
};
static const AniFrameSpec ani_pair[2] = {
    { { 20, 20, 32, 21, true, 0, 0, -1 }, NULL, 0, 0 },
    { { 20, 20, 32, 22, true, 0, 0, -1 }, NULL, 0, 0 }
};
static const AniFrameSpec ani_sizes[2] = {
    { { 16, 16, 32, 31, false, 0, 0, -1 }, NULL, 0, 0 },
    { { 40, 40, 24, 32, false, 0, 0, -1 }, NULL, 0, 0 }
};
static const AniFrameSpec ani_one[1] = { { { 16, 16, 32, 41, true, 0, 0, -1 }, NULL, 0, 0 } };
static const AniFrameSpec ani_cut[1] = { { { 16, 16, 32, 42, false, 0, 0, -1 }, NULL, 60, 0 } };
static const AniFrameSpec ani_bad_fourcc[1] = { { { 16, 16, 32, 43, true, 0, 0, -1 }, "fram", 0, 0 } };
static const AniFrameSpec ani_bad_type[1] = { { { 16, 16, 32, 44, true, 0, 0, -1 }, NULL, 0, 5 } };

static const int ani_seq_spin[4]   = { 0, 1, 1, 0 };
static const int ani_rate_four[4]  = { 6, 12, 6, 18 };
static const int ani_bad_seq[3]    = { 0, 1, 2 };
static const int ani_short_rate[2] = { 10, 20 };

static int ani_big_seq[65536];
static int ani_big_rate[65536];

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_spin_ani)
{
    /* 6 jiffies a step: 100 ms. */
    static const AniSpec spin_spec = { 3, 3, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_spin };
    fixture_write_ani("ani_spin.ani", &spin_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_seq_ani)
{
    static const AniSpec seq_spec = { 2, 4, 30, 0, 1, NULL, 0, ani_seq_spin, 4, NULL, false, ani_pair };
    fixture_write_ani("ani_seq.ani", &seq_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_rate_ani)
{
    static const AniSpec rate_spec = { 4, 4, 1, 0, 1, ani_rate_four, 4, NULL, 0, NULL, false, ani_four };
    fixture_write_ani("ani_rate.ani", &rate_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_sizes_ani)
{
    static const AniSpec sizes_spec = { 2, 2, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_sizes };
    fixture_write_ani("ani_sizes.ani", &sizes_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_big_ani)
{
    for (int i = 0; i < 65536; ++i) { ani_big_seq[i] = 0; ani_big_rate[i] = 3; }
    static const AniSpec big_spec = { 1, 65536, 6, 0, 1, ani_big_rate, 65536, ani_big_seq, 65536, NULL, false, ani_one };
    fixture_write_ani("ani_big.ani", &big_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_bad_head_ani)
{
    static const AniSpec head40 = { 1, 1, 6, 40, 1, NULL, 0, NULL, 0, NULL, false, ani_one };
    fixture_write_ani("ani_bad_head.ani", &head40);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_no_frames_ani)
{
    static const AniSpec no_frames = { 2, 2, 6, 0, 1, NULL, 0, NULL, 0, NULL, true, NULL };
    fixture_write_ani("ani_no_frames.ani", &no_frames);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_no_icon_ani)
{
    static const AniSpec bad_fourcc_sp = { 1, 1, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_bad_fourcc };
    fixture_write_ani("ani_no_icon.ani", &bad_fourcc_sp);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_bad_cur_ani)
{
    static const AniSpec bad_type_sp = { 1, 1, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_bad_type };
    fixture_write_ani("ani_bad_cur.ani", &bad_type_sp);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_bad_seq_ani)
{
    static const AniSpec bad_seq_spec = { 2, 3, 6, 0, 1, NULL, 0, ani_bad_seq, 3, NULL, false, ani_pair };
    fixture_write_ani("ani_bad_seq.ani", &bad_seq_spec);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_bad_rate_ani)
{
    static const AniSpec short_rate_sp = { 4, 3, 6, 0, 1, ani_short_rate, 2, NULL, 0, NULL, false, ani_four };
    fixture_write_ani("ani_bad_rate.ani", &short_rate_sp);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_zero_frames_ani)
{
    static const AniSpec zero_frames = { 0, 1, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, NULL };
    fixture_write_ani("ani_zero_frames.ani", &zero_frames);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_zero_steps_ani)
{
    static const AniSpec zero_steps = { 1, 0, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_one };
    fixture_write_ani("ani_zero_steps.ani", &zero_steps);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_no_flag_ani)
{
    static const AniSpec no_flag = { 1, 1, 6, 0, 0, NULL, 0, NULL, 0, NULL, false, ani_one };
    fixture_write_ani("ani_no_flag.ani", &no_flag);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_cut_frame_ani)
{
    static const AniSpec cut_frame = { 1, 1, 6, 0, 1, NULL, 0, NULL, 0, NULL, false, ani_cut };
    fixture_write_ani("ani_cut_frame.ani", &cut_frame);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_ani_cut_head_ani)
{
    /* A container cut inside its head. */
    static const unsigned char short_head[8] = { 'R','I','F','F', 0x40, 0, 0, 0 };
    fixture_write_raw("ani_cut_head.ani", short_head, sizeof short_head);
}
