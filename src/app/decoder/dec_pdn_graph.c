#include "../definc.h"

#include "dec_pdn_graph.h"

#include <string.h>

#include "../util.h"
#include "../stream.h"

/* ------------------------------------------------------------ graph reading */

static bool pdn_read(PdnGraph* g, void* dst, size_t count)
{
    app_assert(g != NULL);
    if (g->bad) return false;
    if (source_read(g->src, dst, count) != count) {
        g->bad = true;
        util_set_error("the pdn object graph ends at byte %lld", source_pos(g->src));
        return false;
    }
    return true;
}

static bool pdn_i32(PdnGraph* g, int* out)
{
    unsigned char b[4];
    if (!pdn_read(g, b, sizeof b)) return false;
    *out = (int)pdn_le32(b);
    return true;
}

static bool pdn_i64(PdnGraph* g, long long* out)
{
    unsigned char b[8];
    if (!pdn_read(g, b, sizeof b)) return false;
    *out = (long long)((unsigned long long)pdn_le32(b) |
                       ((unsigned long long)pdn_le32(b + 4) << 32));
    return true;
}

/* A LengthPrefixedString: its byte count in little-endian 7-bit groups. */
static bool pdn_string(PdnGraph* g, char** out)
{
    app_assert(out != NULL);
    *out = NULL;

    size_t len = 0;
    int shift = 0;
    for (;;) {
        unsigned char b;
        if (!pdn_read(g, &b, 1)) return false;
        len |= (size_t)(b & 0x7F) << shift;
        shift += 7;
        if (!(b & 0x80)) break;
        if (shift > 28) {
            g->bad = true;
            util_set_error("the pdn object graph has a string length beyond 28 bits");
            return false;
        }
    }

    char* s = (char*)heap_alloc(len + 1);
    if (!s) {
        g->bad = true;
        util_set_error("out of memory for a pdn name of %u bytes", (unsigned)len);
        return false;
    }
    if (len && !pdn_read(g, s, len)) { free(s); return false; }
    s[len] = '\0';
    *out = s;
    return true;
}

static bool pdn_primitive(PdnGraph* g, int type, long long* out)
{
    app_assert(out != NULL);
    *out = 0;

    switch (type) {
        case PRIM_BOOLEAN:
        case PRIM_BYTE:
        case PRIM_SBYTE: {
            unsigned char b;
            if (!pdn_read(g, &b, 1)) return false;
            *out = b;
            return true;
        }
        case PRIM_CHAR: {
            /* One Unicode code unit in UTF-8. */
            unsigned char b;
            if (!pdn_read(g, &b, 1)) return false;
            int extra = 0;
            if (b >= 0xF0) extra = 3;
            else if (b >= 0xE0) extra = 2;
            else if (b >= 0xC0) extra = 1;
            for (int i = 0; i < extra; ++i)
                if (!pdn_read(g, &b, 1)) return false;
            return true;
        }
        case PRIM_INT16: {
            unsigned char b[2];
            if (!pdn_read(g, b, sizeof b)) return false;
            *out = (short)((unsigned)b[0] | ((unsigned)b[1] << 8));
            return true;
        }
        case PRIM_UINT16: {
            unsigned char b[2];
            if (!pdn_read(g, b, sizeof b)) return false;
            *out = (long long)((unsigned)b[0] | ((unsigned)b[1] << 8));
            return true;
        }
        case PRIM_INT32: {
            int v;
            if (!pdn_i32(g, &v)) return false;
            *out = v;
            return true;
        }
        case PRIM_UINT32: {
            unsigned char b[4];
            if (!pdn_read(g, b, sizeof b)) return false;
            *out = (long long)pdn_le32(b);
            return true;
        }
        case PRIM_INT64:
        case PRIM_UINT64:
        case PRIM_TIMESPAN:
        case PRIM_DATETIME:
            return pdn_i64(g, out);
        case PRIM_DOUBLE: {
            unsigned char b[8];
            return pdn_read(g, b, sizeof b);
        }
        case PRIM_SINGLE: {
            unsigned char b[4];
            return pdn_read(g, b, sizeof b);
        }
        case PRIM_DECIMAL:
        case PRIM_STRING: {
            char* s;
            if (!pdn_string(g, &s)) return false;
            free(s);
            return true;
        }
        case PRIM_NULL:
            return true;
        default:
            g->bad = true;
            util_set_error("the pdn object graph names primitive type %d, which the protocol does not use", type);
            return false;
    }
}

PdnObject* pdn_obj_find(PdnGraph* g, int id)
{
    app_assert(g != NULL);
    for (int i = 0; i < g->n; ++i)
        if (g->objs[i]->id == id) return g->objs[i];
    return NULL;
}

static const PdnMember* pdn_member(const PdnObject* o, const char* name)
{
    app_assert(o != NULL);
    app_assert(name != NULL);
    for (int i = 0; i < o->count; ++i)
        if (o->members[i].name && strcmp(o->members[i].name, name) == 0)
            return &o->members[i];
    return NULL;
}

long long pdn_member_num(const PdnObject* o, const char* name, long long fallback)
{
    const PdnMember* m = pdn_member(o, name);
    return m ? m->num : fallback;
}

PdnObject* pdn_member_object(PdnGraph* g, const PdnObject* o, const char* name)
{
    app_assert(g != NULL);
    app_assert(o != NULL);
    const PdnMember* m = pdn_member(o, name);
    return m ? pdn_obj_find(g, m->ref) : NULL;
}

const char* pdn_member_string(PdnGraph* g, const PdnObject* o, const char* name)
{
    app_assert(g != NULL);
    app_assert(o != NULL);
    const PdnMember* m = pdn_member(o, name);
    if (!m) return NULL;
    PdnObject* s = pdn_obj_find(g, m->ref);
    return s ? s->text : NULL;
}

void pdn_obj_free(PdnObject* o)
{
    app_assert(o != NULL);
    free(o->cls);
    free(o->text);
    if (o->members) {
        for (int i = 0; i < o->count; ++i) free(o->members[i].name);
        free(o->members);
    }
    free(o->btype);
    free(o->ptype);
    free(o->items);
    memset(o, 0, sizeof *o);
}
static PdnObject* pdn_obj_add(PdnGraph* g, int id, char* cls, int count)
{
    app_assert(g != NULL);
    app_assert(count >= 0);

    if (g->n == g->cap) {
        int cap = g->cap ? g->cap * 2 : 32;
        PdnObject** grown = (PdnObject**)heap_alloc((size_t)cap * sizeof(PdnObject*));
        if (!grown) {
            g->bad = true;
            util_set_error("out of memory for the pdn object graph");
            free(cls);
            return NULL;
        }
        if (g->n) memcpy(grown, g->objs, (size_t)g->n * sizeof(PdnObject*));
        free(g->objs);
        g->objs = grown;
        g->cap = cap;
    }

    PdnObject* o = (PdnObject*)heap_alloc_zero(sizeof *o);
    if (!o) {
        g->bad = true;
        util_set_error("out of memory for the pdn object graph");
        free(cls);
        return NULL;
    }
    o->id     = id;
    o->cls    = cls;
    o->count  = count;
    g->objs[g->n++] = o;

    if (count > 0) {
        o->members = (PdnMember*)heap_alloc_zero((size_t)count * sizeof(PdnMember));
        o->btype   = (unsigned char*)heap_alloc_zero((size_t)count);
        o->ptype   = (unsigned char*)heap_alloc_zero((size_t)count);
        if (!o->members || !o->btype || !o->ptype) {
            free(o->members);
            free(o->btype);
            free(o->ptype);
            o->members = NULL;
            o->btype   = NULL;
            o->ptype   = NULL;
            g->bad = true;
            util_set_error("out of memory for the members of the pdn class '%s'", cls ? cls : "");
            return NULL;
        }
        for (int i = 0; i < count; ++i) o->members[i].ref = -1;
    }
    return o;
}

static bool pdn_record(PdnGraph* g, int* out_id, bool* ended);

static bool pdn_values(PdnGraph* g, PdnObject* o)
{
    app_assert(o != NULL);

    for (int i = 0; i < o->count; ++i) {
        if (o->btype && o->btype[i] == BIN_PRIMITIVE) {
            long long v = 0;
            if (!pdn_primitive(g, o->ptype[i], &v)) return false;
            o->members[i].num = v;
            o->members[i].ref = -1;
            continue;
        }

        int id = -1;
        bool end = false;
        if (!pdn_record(g, &id, &end)) return false;
        if (end) {
            g->bad = true;
            util_set_error("the pdn object graph ends inside a member value");
            return false;
        }
        o->members[i].ref = id;
    }
    return true;
}

static bool pdn_member_names(PdnGraph* g, PdnObject* o)
{
    for (int i = 0; i < o->count; ++i)
        if (!pdn_string(g, &o->members[i].name)) return false;
    return true;
}

/* The BinaryType of every member, then the additional information each type
   needs: the PrimitiveType for primitives and primitive arrays, the class name
   for system classes, the class name and library id for classes. */
static bool pdn_class_types(PdnGraph* g, PdnObject* o)
{
    for (int i = 0; i < o->count; ++i) {
        unsigned char t;
        if (!pdn_read(g, &t, 1)) return false;
        o->btype[i] = t;
    }

    for (int i = 0; i < o->count; ++i) {
        if (o->btype[i] == BIN_PRIMITIVE || o->btype[i] == BIN_PRIMITIVE_ARRAY) {
            unsigned char p;
            if (!pdn_read(g, &p, 1)) return false;
            o->ptype[i] = p;
        } else if (o->btype[i] == BIN_SYSTEM_CLASS || o->btype[i] == BIN_CLASS) {
            char* s;
            if (!pdn_string(g, &s)) return false;
            free(s);
            if (o->btype[i] == BIN_CLASS) {
                int lib;
                if (!pdn_i32(g, &lib)) return false;
            }
        }
    }
    return true;
}

static bool pdn_items(PdnGraph* g, PdnObject* o, long long total, int prim_type)
{
    if (total <= 0) return true;

    if (prim_type > 0) {
        for (long long i = 0; i < total; ++i) {
            long long v = 0;
            if (!pdn_primitive(g, prim_type, &v)) return false;
        }
        return true;
    }

    if (o) {
        o->items = (int*)heap_alloc_zero((size_t)total * sizeof(int));
        if (!o->items) {
            g->bad = true;
            util_set_error("out of memory for the %lld entries of a pdn array", total);
            return false;
        }
        o->item_count = (int)total;
    }

    for (long long i = 0; i < total; ++i) {
        int id = -1;
        bool end = false;
        if (!pdn_record(g, &id, &end)) return false;
        if (end) {
            g->bad = true;
            util_set_error("the pdn object graph ends inside an array");
            return false;
        }
        if (o) o->items[i] = id;
    }
    return true;
}

/* One record. `out_id` gets the id the record stands for (-1 for a null);
   `ended` is set by MessageEnd. */
static bool pdn_record(PdnGraph* g, int* out_id, bool* ended)
{
    app_assert(g != NULL);
    app_assert(out_id != NULL);
    app_assert(ended != NULL);
    *out_id = -1;
    *ended  = false;

    if (g->cancel && g->cancel(g->cancel_cookie)) {
        g->bad = true;
        return false;
    }

    unsigned char rt;
    if (!pdn_read(g, &rt, 1)) return false;

    switch (rt) {
        case REC_HEADER: {
            /* RootId, HeaderId, MajorVersion, MinorVersion. */
            int root, header_id, major, minor;
            if (!pdn_i32(g, &root) || !pdn_i32(g, &header_id)) return false;
            if (!pdn_i32(g, &major) || !pdn_i32(g, &minor)) return false;
            if (major != 1 || minor != 0) {
                g->bad = true;
                util_set_error("the pdn object graph has format version %d.%d", major, minor);
                return false;
            }
            g->root  = root;
            *out_id = root;
            return true;
        }

        case REC_BINARY_LIBRARY: {
            int id;
            char* name;
            if (!pdn_i32(g, &id)) return false;
            if (!pdn_string(g, &name)) return false;
            free(name);
            return true;
        }

        case REC_CLASS_TYPED:
        case REC_SYSTEM_CLASS_TYPED: {
            int id, count;
            char* cls;
            if (!pdn_i32(g, &id) || !pdn_string(g, &cls) || !pdn_i32(g, &count)) return false;
            if (count < 0) {
                free(cls);
                g->bad = true;
                util_set_error("the pdn class '%s' declares %d members", cls, count);
                return false;
            }
            PdnObject* o = pdn_obj_add(g, id, cls, count);
            if (!o) return false;
            if (!pdn_member_names(g, o)) return false;
            if (!pdn_class_types(g, o)) return false;
            if (rt == REC_CLASS_TYPED) {
                int lib;
                if (!pdn_i32(g, &lib)) return false;
            }
            if (!pdn_values(g, o)) return false;
            *out_id = o->id;
            return true;
        }

        case REC_CLASS:
        case REC_SYSTEM_CLASS: {
            int id, count;
            char* cls;
            if (!pdn_i32(g, &id) || !pdn_string(g, &cls) || !pdn_i32(g, &count)) return false;
            if (count < 0) {
                free(cls);
                g->bad = true;
                util_set_error("the pdn class '%s' declares %d members", cls, count);
                return false;
            }
            PdnObject* o = pdn_obj_add(g, id, cls, count);
            if (!o) return false;
            if (!pdn_member_names(g, o)) return false;
            if (!pdn_values(g, o)) return false;   /* no types: every member is a record */
            *out_id = o->id;
            return true;
        }

        case REC_CLASS_WITH_ID: {
            int id, def;
            if (!pdn_i32(g, &id) || !pdn_i32(g, &def)) return false;
            PdnObject* src = pdn_obj_find(g, def);
            if (!src) {
                g->bad = true;
                util_set_error("the pdn object graph uses class %d before defining it", def);
                return false;
            }
            char* cls = (char*)heap_alloc(strlen(src->cls ? src->cls : "") + 1);
            if (!cls) {
                g->bad = true;
                util_set_error("out of memory for the pdn class '%s'", src->cls ? src->cls : "");
                return false;
            }
            strcpy(cls, src->cls ? src->cls : "");

            PdnObject* o = pdn_obj_add(g, id, cls, src->count);
            if (!o) return false;
            for (int i = 0; i < src->count; ++i) {
                const char* nm = src->members[i].name;
                size_t len = nm ? strlen(nm) : 0;
                o->members[i].name = (char*)heap_alloc(len + 1);
                if (!o->members[i].name) {
                    g->bad = true;
                    util_set_error("out of memory for a pdn member name");
                    return false;
                }
                if (len) memcpy(o->members[i].name, nm, len);
                o->members[i].name[len] = '\0';
                o->btype[i] = src->btype ? src->btype[i] : BIN_OBJECT;
                o->ptype[i] = src->ptype ? src->ptype[i] : 0;
            }
            if (!pdn_values(g, o)) return false;
            *out_id = o->id;
            return true;
        }

        case REC_OBJECT_STRING: {
            int id;
            char* s;
            if (!pdn_i32(g, &id) || !pdn_string(g, &s)) return false;
            PdnObject* o = pdn_obj_add(g, id, NULL, 0);
            if (o) o->text = s;
            else   free(s);
            *out_id = id;
            return true;
        }

        case REC_BINARY_ARRAY: {
            int id, rank;
            unsigned char atype;
            if (!pdn_i32(g, &id) || !pdn_read(g, &atype, 1) || !pdn_i32(g, &rank)) return false;
            if (rank < 0) {
                g->bad = true;
                util_set_error("the pdn array %d declares a negative rank", id);
                return false;
            }

            long long total = 1;
            for (int i = 0; i < rank; ++i) {
                int dim;
                if (!pdn_i32(g, &dim)) return false;
                total *= (long long)dim;
            }
            /* An offset array carries a lower bound per dimension. */
            if (atype >= ARR_SINGLE_OFFSET && atype <= ARR_RECT_OFFSET) {
                for (int i = 0; i < rank; ++i) {
                    int lower;
                    if (!pdn_i32(g, &lower)) return false;
                }
            }

            unsigned char te;
            if (!pdn_read(g, &te, 1)) return false;

            int prim = 0;
            if (te == BIN_PRIMITIVE || te == BIN_PRIMITIVE_ARRAY) {
                unsigned char pt;
                if (!pdn_read(g, &pt, 1)) return false;
                prim = pt;
            } else if (te == BIN_SYSTEM_CLASS || te == BIN_CLASS) {
                char* s;
                if (!pdn_string(g, &s)) return false;
                free(s);
                if (te == BIN_CLASS) {
                    int lib;
                    if (!pdn_i32(g, &lib)) return false;
                }
            }

            *out_id = id;
            return pdn_items(g, NULL, total, prim);
        }

        case REC_MEMBER_PRIMITIVE: {
            unsigned char pt;
            long long v = 0;
            if (!pdn_read(g, &pt, 1)) return false;
            return pdn_primitive(g, pt, &v);
        }

        case REC_MEMBER_REFERENCE: {
            int id;
            if (!pdn_i32(g, &id)) return false;
            *out_id = id;
            return true;
        }

        case REC_OBJECT_NULL:
        case REC_NULL_MULTIPLE_256:
        case REC_NULL_MULTIPLE: {
            if (rt == REC_NULL_MULTIPLE_256) {
                unsigned char n;
                if (!pdn_read(g, &n, 1)) return false;
            } else {
                int n;
                if (!pdn_i32(g, &n)) return false;
            }
            *out_id = -1;
            return true;
        }

        case REC_ARRAY_PRIMITIVE: {
            int id, length;
            unsigned char pt;
            if (!pdn_i32(g, &id) || !pdn_i32(g, &length) || !pdn_read(g, &pt, 1)) return false;
            if (length < 0) {
                g->bad = true;
                util_set_error("the pdn array %d declares %d entries", id, length);
                return false;
            }
            return pdn_items(g, NULL, length, pt);
        }

        case REC_ARRAY_OBJECT: {
            int id, length;
            if (!pdn_i32(g, &id) || !pdn_i32(g, &length)) return false;
            if (length < 0) {
                g->bad = true;
                util_set_error("the pdn array %d declares %d entries", id, length);
                return false;
            }
            PdnObject* o = pdn_obj_add(g, id, NULL, 0);
            if (!o) return false;
            *out_id = id;
            return pdn_items(g, o, length, 0);
        }

        case REC_ARRAY_STRING: {
            int id, length;
            if (!pdn_i32(g, &id) || !pdn_i32(g, &length)) return false;
            for (int i = 0; i < length; ++i) {
                char* s;
                if (!pdn_string(g, &s)) return false;
                free(s);
            }
            *out_id = id;
            return true;
        }

        case REC_MESSAGE_END:
            *ended = true;
            return true;

        default:
            g->bad = true;
            util_set_error("the pdn object graph has an unknown record type %d", rt);
            return false;
    }
}

bool pdn_read_graph(PdnGraph* g, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(g != NULL);
    g->cancel        = cancel;
    g->cancel_cookie = cancel_cookie;

    while (!g->bad) {
        int id = -1;
        bool end = false;
        if (!pdn_record(g, &id, &end)) return false;
        if (end) return true;
    }
    return false;
}
