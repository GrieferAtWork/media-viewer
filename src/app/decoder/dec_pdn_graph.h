#ifndef APP_DECODER_DEC_PDN_GRAPH_H
#define APP_DECODER_DEC_PDN_GRAPH_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_pdn_graph.c - the .NET BinaryFormatter object graph of a .pdn file
   (MS-NRBF): every record is turned into a PdnObject with its members, and the
   graph is read up to its MessageEnd. doc/decoders/pdn.md.
   -------------------------------------------------------------------------- */

/* Record types of the BinaryFormatter stream (MS-NRBF 2.1.2.2). */
enum pdn_record {
    REC_HEADER             = 0,
    REC_CLASS_WITH_ID      = 1,
    REC_SYSTEM_CLASS       = 2,
    REC_CLASS              = 3,
    REC_SYSTEM_CLASS_TYPED = 4,
    REC_CLASS_TYPED        = 5,
    REC_OBJECT_STRING      = 6,
    REC_BINARY_ARRAY       = 7,
    REC_MEMBER_PRIMITIVE   = 8,
    REC_MEMBER_REFERENCE   = 9,
    REC_OBJECT_NULL        = 10,
    REC_MESSAGE_END        = 11,
    REC_BINARY_LIBRARY     = 12,
    REC_NULL_MULTIPLE_256  = 13,
    REC_NULL_MULTIPLE      = 14,
    REC_ARRAY_PRIMITIVE    = 15,
    REC_ARRAY_OBJECT       = 16,
    REC_ARRAY_STRING       = 17
};

/* Shape of a BinaryArray record (MS-NRBF 2.1.2.4). */
enum pdn_array_type {
    ARR_SINGLE            = 0,
    ARR_JAGGED            = 1,
    ARR_RECTANGULAR      = 2,
    ARR_SINGLE_OFFSET    = 3,
    ARR_JAGGED_OFFSET    = 4,
    ARR_RECT_OFFSET      = 5
};

/* BinaryType of a member (MS-NRBF 2.1.2.3). */
enum pdn_binary_type {
    BIN_PRIMITIVE       = 0,
    BIN_STRING          = 1,
    BIN_OBJECT          = 2,
    BIN_SYSTEM_CLASS    = 3,
    BIN_CLASS           = 4,
    BIN_OBJECT_ARRAY    = 5,
    BIN_STRING_ARRAY    = 6,
    BIN_PRIMITIVE_ARRAY = 7
};

/* PrimitiveType of a member value (MS-NRBF 2.1.2.3). Value 4 is unused by the
   protocol and never written. */
enum pdn_primitive_type {
    PRIM_BOOLEAN  = 1,
    PRIM_BYTE     = 2,
    PRIM_CHAR     = 3,
    PRIM_DECIMAL  = 5,
    PRIM_DOUBLE   = 6,
    PRIM_INT16    = 7,
    PRIM_INT32    = 8,
    PRIM_INT64    = 9,
    PRIM_SBYTE    = 10,
    PRIM_SINGLE   = 11,
    PRIM_TIMESPAN = 12,
    PRIM_DATETIME = 13,
    PRIM_UINT16   = 14,
    PRIM_UINT32   = 15,
    PRIM_UINT64   = 16,
    PRIM_NULL     = 17,
    PRIM_STRING   = 18
};

typedef struct PdnMember {
    char*     name;    /* [owned] the member name as written */
    long long num;     /* the primitive value; unused when the member is not one */
    int       ref;     /* id of the object the member points at; -1 for a primitive or a null */
} PdnMember;

typedef struct PdnObject {
    int            id;
    char*          cls;      /* [0..1] [owned] the class name */
    char*          text;     /* [0..1] [owned] the value of a string record */
    int            count;
    PdnMember*     members;  /* [0..1] [owned] [0..count] */
    unsigned char* btype;    /* [0..1] [owned] [0..count] BinaryType of every member */
    unsigned char* ptype;    /* [0..1] [owned] [0..count] PrimitiveType where btype is primitive */
    int*           items;    /* [0..1] [owned] [0..item_count] ids of an array's entries, -1 for null */
    int            item_count;
} PdnObject;

typedef struct PdnGraph {
    ByteSource*    src;           /* [1..1] [const] the stream the records come from */
    CancelCheckFn  cancel;        /* [0..1] the predicate of the call in progress */
    void*          cancel_cookie; /* [0..1] handed to it */

    PdnObject**    objs;          /* [owned] [0..n] every object the graph held */
    int            n;
    int            cap;
    int            root;          /* id of the root object */
    bool           bad;           /* a read failed; util_last_error says why */
} PdnGraph;

static inline unsigned pdn_le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static inline unsigned pdn_be32(const unsigned char* p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8)  | (unsigned)p[3];
}

/* Read every record up to MessageEnd. False on a malformed graph or a cancel;
   util_last_error carries the reason of a malformed one. */
bool pdn_read_graph(PdnGraph* g, CancelCheckFn cancel, void* cancel_cookie);
void pdn_obj_free(PdnObject* o);

/* The object with this id, or NULL when the graph holds none. */
PdnObject*   pdn_obj_find(PdnGraph* g, int id);

/* The member named `name` of `o`, its primitive value (or `fallback` when the
   member is missing or holds a reference), and the object a reference points at. */
long long    pdn_member_num(const PdnObject* o, const char* name, long long fallback);
PdnObject*   pdn_member_object(PdnGraph* g, const PdnObject* o, const char* name);

/* The string a member holds, NULL when the member is missing or is not one. */
const char*  pdn_member_string(PdnGraph* g, const PdnObject* o, const char* name);

#endif
