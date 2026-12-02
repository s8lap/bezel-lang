// bezel_runtime_serialization.cpp — JSON + binary (de)serialization, tier-3 identity-tag graphs.
// Split from bezel_runtime.cpp per #1414 stage 2 (behavior-preserving motion).
#include "bezel_runtime_internal.hpp"

// ============================================================
// BinarySerializer / BinaryDeserializer runtime  (§2.15 / §9.8)
// ============================================================
// All extern "C" function signatures match bezel_runtime.h exactly.
// Internal types use the bz_array_t / bz_string_struct layouts defined
// earlier in this file.

// --- writer state -----------------------------------------------------------

// §9.8 / tier-3 graph serialization: wire markers for the identity-tag protocol.
// Written before each class-typed component in `serialized graph` mode:
//   BZ_SER_INLINE (0x01) + LE32 tag_id  → first owning reach of this object
//   BZ_SER_REF    (0x02) + LE32 tag_id  → back-edge / shared reference
// Under `serialized tree` mode these markers are NOT emitted (legacy path).
#define BZ_SER_INLINE 0x01
#define BZ_SER_REF    0x02

// fix #9944 / stdlib §2.15 (v0.361): the BINARY format's VALUE TAGS.
//
// Every value on the binary wire is a 1-byte KIND tag followed by that kind's
// payload.  The tag is what makes a NULL distinguishable from a value whose
// FIRST payload byte is 0x00: the old encoding wrote a null as a bare 0x00
// byte and the reader decided "null vs value" by peeking one byte, so any
// payload beginning with 0x00 was misread as null (`long? = 6000000000L` —
// LE64 `00 BC 0A 16 …` — read back as null; `bool? = false` — one 0x00 byte —
// read back as null).  A tag is prefix-free, so the decision is exact in every
// context: a field value, an array element, or a top-level value.
//
// The tags are internal to the binary format (stdlib §2.15: "The binary
// format's tag encoding is internal to it"), so they are free to change: the
// format "is not a stable interchange format across Bezel versions".
//
// 0x01 / 0x02 stay reserved for the §9.8 tier-3 graph markers above (they
// precede a class-typed value, not a value of their own).
#define BZ_BIN_NULL    0x00
#define BZ_BIN_INT     0x03
#define BZ_BIN_UINT    0x04
#define BZ_BIN_FLOAT   0x05
#define BZ_BIN_BOOL    0x06
#define BZ_BIN_STRING  0x07
#define BZ_BIN_CHAR    0x08
#define BZ_BIN_DECIMAL 0x09
#define BZ_BIN_OBJECT  0x0A
#define BZ_BIN_ARRAY   0x0B

// JSON serializer state (used when kind == 1).
// The output is accumulated in buf/used/cap (same as binary, but UTF-8 JSON text).
// Nesting depth is tracked for comma logic; `needs_comma[d]` = true when the
// current value at depth d needs a comma written before it.
// Depth limit: BZ_JSER_MAX_DEPTH (must match §2.15 MaxDepth default = 64).
#define BZ_JSER_MAX_DEPTH 64
struct bz_jser_state_t {
    int     depth;                         // current nesting depth
    bool    needs_comma[BZ_JSER_MAX_DEPTH]; // does a comma precede the next value?
    // fix #687 / stdlib §2.15 JsonOptions:
    bool    indented;           // pretty-print with newlines
    int32_t indent_width;       // spaces per indent level (default 2)
    int32_t max_depth;          // nesting guard: 0 = unlimited, >0 = raise when exceeded
    bool    after_field_name;   // true after WriteFieldName; skip extra indent for value
};

struct bz_binser_t {
    // fix #8533 (§28.5, v0.357): the runtime type tag — word 0 is
    // bz_binser_vtable, so a serializer held in an `IDisposable` slot is
    // disposed by the class protocol (slot 2 = bz_binser_obj_dispose, then
    // the caller reclaims the struct) instead of having its output buffer
    // called as a vtable.
    void*    vtable;
    uint8_t* buf;
    int64_t  used;   // bytes written so far
    int64_t  cap;    // allocated capacity
    int8_t   kind;   // 0 = binary (default), 1 = JSON

    // JSON state (only valid when kind == 1).
    bz_jser_state_t json;

    // §9.8 tier-3: identity-tag table (pointer → tag_id) for `serialized graph`.
    // tag_ptrs[i] = the object pointer for tag_id (i+1).  tag_id=0 means "not seen".
    // The table is allocated on first use (null when no graph serialization active).
    void**   tag_ptrs;
    int32_t  tag_count;  // number of assigned tags (= tag_ptrs size in use)
    int32_t  tag_cap;    // allocated capacity of tag_ptrs

    // §2.15 v0.139 JSON: pending inline tag_id to emit as `"$id":n` at the start
    // of the next begin_object call.  write_inline_tag stores the id here; zero
    // means no pending tag.  This defers the emission until after `{` is written.
    int32_t  json_pending_tag_id;

    // fix #9568 / stdlib §2.15 (v0.360) *Binary mapping* + *Unknown-field
    // policy*: the binary format "is length-prefixed and self-describing
    // enough to be read back without the schema", and a lenient read skips an
    // unrecognized field's value via SkipValue, "which consumes the value
    // including any nested object/array structure".  A scalar value carries no
    // shape of its own (an `int` is 8 raw bytes), so every FIELD VALUE is
    // length-prefixed: WriteFieldName writes the name, then a LE32 placeholder
    // whose offset is recorded here; the next WriteFieldName at the same
    // object level, that object's EndObject, or ToBytes backpatches it with
    // the value's byte length.  One entry per open binary object, plus entry 0
    // for the top level (a hand-written stream may name a field outside any
    // object).  -1 = no field value pending at that level.
    int64_t* bin_field_slot;
    int32_t  bin_field_depth;  // index of the innermost open level (0 = top)
    int32_t  bin_field_cap;    // allocated entries of bin_field_slot
};

// fix #1762 finding R5: realloc-into-same-pointer leaks on failure — keep the
// original buffer intact instead of overwriting it with NULL.
//
// A failed growth TERMINATES per spec §31.4 ("collection growth" / "string
// construction"). The serializer does not bound-check on write, so every other
// posture is unsafe: the first cut of this fix returned void and documented the
// resulting overrun as acceptable ("strictly a leak fix"), which turns a
// deterministic NULL-deref crash into a silent heap-buffer-overflow; dropping
// the write instead would emit a silently TRUNCATED payload that no reader can
// distinguish from a short one.
static void bz_binser_ensure(bz_binser_t* s, int64_t need) {
    if (s->used + need <= s->cap) return;
    int64_t newcap = s->cap == 0 ? 256 : s->cap;
    while (newcap < s->used + need) newcap *= 2;
    void* tmp = realloc(s->buf, (size_t)newcap);
    if (!tmp) bz_alloc_fail("serializer buffer growth");
    s->buf = static_cast<uint8_t*>(tmp);
    s->cap = newcap;
}

static void bz_binser_write_byte_impl(bz_binser_t* s, uint8_t b) {
    bz_binser_ensure(s, 1);
    s->buf[s->used++] = b;
}

static void bz_binser_write_le32_impl(bz_binser_t* s, uint32_t v) {
    bz_binser_ensure(s, 4);
    s->buf[s->used+0] = (uint8_t)(v);
    s->buf[s->used+1] = (uint8_t)(v >> 8);
    s->buf[s->used+2] = (uint8_t)(v >> 16);
    s->buf[s->used+3] = (uint8_t)(v >> 24);
    s->used += 4;
}

static void bz_binser_write_le64_impl(bz_binser_t* s, uint64_t v) {
    bz_binser_ensure(s, 8);
    for (int i = 0; i < 8; ++i)
        s->buf[s->used+i] = (uint8_t)(v >> (8*i));
    s->used += 8;
}

// Write LE32 length + raw UTF-8 bytes (no NUL), per §2.15 wire format.
static void bz_binser_write_utf8_bytes(bz_binser_t* s, const char* data, int64_t byte_len) {
    bz_binser_write_le32_impl(s, (uint32_t)byte_len);
    if (byte_len > 0) {
        bz_binser_ensure(s, byte_len);
        memcpy(s->buf + s->used, data, (size_t)byte_len);
        s->used += byte_len;
    }
}

// fix #9568 (stdlib §2.15, v0.360): the field-value length prefix stack (see
// bz_binser_t::bin_field_slot).  Level 0 always exists once touched.
static void bz_binser_field_levels_ensure(bz_binser_t* s, int32_t depth) {
    if (depth < s->bin_field_cap) return;
    int32_t newcap = s->bin_field_cap == 0 ? 8 : s->bin_field_cap;
    while (newcap <= depth) newcap *= 2;
    void* tmp = realloc(s->bin_field_slot, (size_t)newcap * sizeof(int64_t));
    if (!tmp) bz_alloc_fail("binary serializer field-length stack growth");
    s->bin_field_slot = static_cast<int64_t*>(tmp);
    for (int32_t i = s->bin_field_cap; i < newcap; ++i) s->bin_field_slot[i] = -1;
    s->bin_field_cap = newcap;
}

// Backpatch the pending field-value length at `level` with the bytes written
// since its placeholder.
static void bz_binser_patch_field_len(bz_binser_t* s, int32_t level) {
    if (level < 0 || level >= s->bin_field_cap) return;
    int64_t slot = s->bin_field_slot[level];
    if (slot < 0 || slot + 4 > s->used) return;
    uint32_t v = (uint32_t)(s->used - slot - 4);
    s->buf[slot+0] = (uint8_t)(v);
    s->buf[slot+1] = (uint8_t)(v >> 8);
    s->buf[slot+2] = (uint8_t)(v >> 16);
    s->buf[slot+3] = (uint8_t)(v >> 24);
}

// The current level's field value is complete: patch it and clear the slot.
static void bz_binser_close_field(bz_binser_t* s) {
    int32_t lv = s->bin_field_depth;
    if (lv < 0 || lv >= s->bin_field_cap) return;
    bz_binser_patch_field_len(s, lv);
    s->bin_field_slot[lv] = -1;
}

extern "C" {

void* bz_binser_alloc(void) {
    auto* s = static_cast<bz_binser_t*>(calloc(1, sizeof(bz_binser_t)));
    s->vtable = (void*)bz_binser_vtable;
    s->kind      = 0;  // binary
    return s;
}

// JSON serializer: same bz_binser_t, kind = 1.
void* bz_jser_alloc(void) {
    auto* s = static_cast<bz_binser_t*>(calloc(1, sizeof(bz_binser_t)));
    s->vtable = (void*)bz_binser_vtable;
    s->kind = 1;  // JSON
    // Defaults per stdlib §2.15: Indented=false, IndentWidth=2, MaxDepth=64.
    s->json.indented     = false;
    s->json.indent_width = 2;
    s->json.max_depth    = 64;
    return s;
}

// fix #687 / stdlib §2.15 JsonOptions: allocate with explicit options.
void* bz_jser_alloc_opts(int8_t indented, int32_t indent_width, int32_t max_depth) {
    auto* s = static_cast<bz_binser_t*>(calloc(1, sizeof(bz_binser_t)));
    s->vtable = (void*)bz_binser_vtable;
    s->kind = 1;  // JSON
    s->json.indented     = (indented != 0);
    s->json.indent_width = (indent_width > 0) ? indent_width : 2;
    s->json.max_depth    = (max_depth > 0) ? max_depth : 64;
    return s;
}

// The serializer's buffers, shared by the typed free below and the vtable
// Dispose slot (fix #8533). Idempotent: it leaves an empty serializer.
static void bz_binser_release_contents(bz_binser_t* s) {
    free(s->buf);
    free(s->tag_ptrs);
    free(s->bin_field_slot);
    s->buf = nullptr;
    s->used = 0;
    s->cap = 0;
    s->tag_ptrs = nullptr;
    s->tag_count = 0;
    s->tag_cap = 0;
    s->bin_field_slot = nullptr;
    s->bin_field_depth = 0;
    s->bin_field_cap = 0;
}

void bz_binser_free(void* serp) {
    if (!serp) return;
    auto* s = static_cast<bz_binser_t*>(serp);
    bz_binser_release_contents(s);
    free(s);
}

// fix #8533 (§28.4 step 2 / §28.5 / §28.11, v0.357): bz_binser_vtable's
// Dispose slot — the class-protocol disposal of a `BinarySerializer` /
// `JsonSerializer` held in an `IDisposable` slot. It does what
// bz_binser_free does EXCEPT free the struct, which the caller's reclaim
// step owns.
void bz_binser_obj_dispose(void* serp) {
    if (serp) bz_binser_release_contents(static_cast<bz_binser_t*>(serp));
}

// The ToString slot. One struct serves both serializers; `kind` tells them
// apart. `JsonSerializer` OVERRIDES ToString (stdlib §2.15: "convenience:
// UTF-8 -> string"), so the dynamic call is that override; a
// `BinarySerializer` has §8.5's default, the qualified type name.
void* bz_binser_obj_tostring(void* serp) {
    if (serp && static_cast<bz_binser_t*>(serp)->kind == 1)
        return bz_jser_to_string(serp);
    static const char bin[] = "System.BinarySerializer";
    return bz_make_string(bin, (int64_t)(sizeof(bin) - 1));
}

// Transfer accumulated bytes as a fresh OwningBuffer<byte> (bz_array_t* with
// elem_size=1).  The serializer's internal buffer is cleared after the copy
// so further writes start fresh.  Caller owns the returned array.
void* bz_binser_to_bytes(void* serp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    // fix #9568: every still-pending field-value length prefix ends here (a
    // well-formed object stream has only level 0's, a top-level field).
    if (s->kind == 0) {
        for (int32_t lv = 0; lv < s->bin_field_cap; ++lv) {
            bz_binser_patch_field_len(s, lv);
            s->bin_field_slot[lv] = -1;
        }
        s->bin_field_depth = 0;
    }
    int64_t len = s->used;
    // Allocate a bz_array_t and bulk-copy the bytes directly.
    void* arr = bz_array_alloc(1, len > 0 ? len : 1);
    if (len > 0) {
        auto* a = static_cast<bz_array_t*>(arr);
        memcpy(a->data, s->buf, (size_t)len);
        a->count = len;
    }
    // Clear internal buffer so the serializer can be reused.
    s->used = 0;
    return arr;
}

// bz_jser_to_bytes: transfer JSON bytes as an OwningBuffer<byte>.
// Same logic as bz_binser_to_bytes but for JSON kind.
void* bz_jser_to_bytes(void* serp) {
    return bz_binser_to_bytes(serp);  // same buffer layout; kind tag is ignored
}

// bz_jser_to_string: decode the UTF-8 JSON bytes into a Bezel string (bz_string_struct*).
// Returns a newly-allocated bz_string_struct*; caller owns it (rc = 1).
void* bz_jser_to_string(void* serp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (!s || s->used == 0) {
        // Return empty string.
        uint8_t* strObj = static_cast<uint8_t*>(calloc(1, (size_t)BZ_STRING_SIZEOF));
        if (!strObj) return nullptr;
        // data = null (empty string has no data), len = 0, width = 1
        strObj[16] = 1;
        bz_string_init_rc(strObj);
        return strObj;
    }
    // Build a bz_string from the UTF-8 bytes in s->buf.
    // bz_binder_read_bz_string is not directly callable here (it needs a binder);
    // re-implement the UTF-8 → code-point decode inline.
    const uint8_t* src    = s->buf;
    int64_t        byte_len = s->used;

    // Pass 1: count code points + find max.
    uint32_t* cps = static_cast<uint32_t*>(malloc((size_t)byte_len * sizeof(uint32_t) + 4));
    if (!cps) return nullptr;
    int64_t ncp = 0;
    uint32_t max_cp = 0;
    int64_t i = 0;
    while (i < byte_len) {
        uint8_t b0 = src[i];
        uint32_t cp;
        int seq;
        if      (b0 < 0x80) { cp = b0;             seq = 1; }
        else if (b0 < 0xC0) { cp = 0xFFFD;         seq = 1; }
        else if (b0 < 0xE0) { cp = b0 & 0x1F;      seq = 2; }
        else if (b0 < 0xF0) { cp = b0 & 0x0F;      seq = 3; }
        else                 { cp = b0 & 0x07;      seq = 4; }
        for (int k = 1; k < seq && i + k < byte_len; ++k)
            cp = (cp << 6) | (src[i + k] & 0x3F);
        i += seq;
        cps[ncp++] = cp;
        if (cp > max_cp) max_cp = cp;
    }
    uint8_t width = (max_cp <= 0xFF) ? 1 : (max_cp <= 0xFFFF) ? 2 : 4;
    size_t data_bytes = (size_t)ncp * width + width;
    uint8_t* buf2 = static_cast<uint8_t*>(malloc(data_bytes));
    if (!buf2) { free(cps); return nullptr; }
    memset(buf2 + (size_t)ncp * width, 0, width);
    for (int64_t j = 0; j < ncp; ++j) {
        if (width == 1)       buf2[j]          = (uint8_t)cps[j];
        else if (width == 2) { uint16_t v = (uint16_t)cps[j]; memcpy(buf2 + j*2, &v, 2); }
        else                 { uint32_t v = cps[j];            memcpy(buf2 + j*4, &v, 4); }
    }
    free(cps);
    uint8_t* strObj = static_cast<uint8_t*>(calloc(1, (size_t)BZ_STRING_SIZEOF));
    if (!strObj) { free(buf2); return nullptr; }
    void* buf2p = buf2;
    memcpy(strObj,      &buf2p, sizeof(void*));
    memcpy(strObj + 8,  &ncp,   sizeof(int64_t));
    strObj[16] = width;
    bz_string_init_rc(strObj);
    return strObj;
}

// ---------------------------------------------------------------------------
// JSON serializer helpers (kind == 1)
//
// §2.15 JSON text rules:
//   WriteInt/WriteUInt → JSON number (decimal digits, no decimal point)
//   WriteFloat → JSON number; NaN/±Infinity → SerializationException
//   WriteDecimal → JSON number without precision loss (printed as decimal)
//   WriteBool → true / false
//   WriteString → quoted, escaped JSON string (\", \\, \n, \r, \t, \uXXXX)
//   WriteChar → one-character JSON string
//   WriteNull → null
//   BeginObject → { (fieldCount advisory, ignored)
//   WriteFieldName → "name":
//   EndObject → }
//   BeginArray → [
//   EndArray → ]
// ---------------------------------------------------------------------------

// Append raw bytes to the serializer buffer (same as binary path).
static void bz_jser_raw(bz_binser_t* s, const char* p, int64_t n) {
    bz_binser_ensure(s, n);
    memcpy(s->buf + s->used, p, (size_t)n);
    s->used += n;
}

// Append a NUL-terminated C string.
static void bz_jser_cstr(bz_binser_t* s, const char* p) {
    bz_jser_raw(s, p, (int64_t)strlen(p));
}

// fix #687 / stdlib §2.15 Indented: emit newline + `depth * indent_width` spaces.
// Only emitted when s->json.indented is true.
static void bz_jser_indent(bz_binser_t* s) {
    if (!s->json.indented) return;
    bz_jser_raw(s, "\n", 1);
    int spaces = s->json.depth * s->json.indent_width;
    for (int i = 0; i < spaces; ++i) bz_jser_raw(s, " ", 1);
}

// If the current depth context needs a comma, write it now and clear the flag.
// This must be called before every value (but NOT before WriteFieldName —
// commas before field names are handled in WriteFieldName itself).
// fix #687: in indented mode, emit newline+indent before array elements
// (but NOT before object-field values, which come right after "fieldname": ).
static void bz_jser_maybe_comma(bz_binser_t* s) {
    int d = s->json.depth;
    if (d >= 0 && d < BZ_JSER_MAX_DEPTH && s->json.needs_comma[d]) {
        bz_jser_cstr(s, ",");
    }
    // In indented mode: emit newline+indent before array elements.
    // after_field_name is set by bz_binser_write_field_name and cleared here,
    // so object field values (which follow ": ") don't get an extra newline.
    if (s->json.indented && d > 0 && !s->json.after_field_name) {
        bz_jser_indent(s);
    }
    s->json.after_field_name = false;
}

// After writing a value at current depth, mark that the NEXT value needs a comma.
static void bz_jser_mark_comma(bz_binser_t* s) {
    int d = s->json.depth;
    if (d >= 0 && d < BZ_JSER_MAX_DEPTH)
        s->json.needs_comma[d] = true;
}

// Write a quoted, escaped JSON string from a bz_string*.
// §2.15: "WriteString produces a quoted, escaped JSON string."
// JSON escaping rules (RFC 8259 §7):
//   " → \"   \ → \\   \n → \n   \r → \r   \t → \t
//   control chars (U+0000..U+001F, except above) → \uXXXX
static void bz_jser_write_string_impl(bz_binser_t* s, void* strp) {
    bz_jser_cstr(s, "\"");
    if (!strp) { bz_jser_cstr(s, "\""); return; }

    // Decode codepoints from bz_string (adaptive width).
    const auto* str = static_cast<const bz_string_struct*>(strp);
    int64_t  len   = str->len;
    uint8_t  width = str->width;
    const uint8_t* data = static_cast<const uint8_t*>(str->data);

    for (int64_t i = 0; i < len; ++i) {
        uint32_t cp;
        if (width == 1)      cp = data[i];
        else if (width == 2) { uint16_t v; memcpy(&v, data + i*2, 2); cp = v; }
        else                 { uint32_t v; memcpy(&v, data + i*4, 4); cp = v; }

        if (cp == '"')       { bz_jser_raw(s, "\\\"", 2); }
        else if (cp == '\\') { bz_jser_raw(s, "\\\\", 2); }
        else if (cp == '\n') { bz_jser_raw(s, "\\n",  2); }
        else if (cp == '\r') { bz_jser_raw(s, "\\r",  2); }
        else if (cp == '\t') { bz_jser_raw(s, "\\t",  2); }
        else if (cp < 0x20) {
            // Other control characters: \uXXXX
            char esc[7];
            snprintf(esc, sizeof(esc), "\\u%04X", (unsigned)cp);
            bz_jser_raw(s, esc, 6);
        } else if (cp < 0x80) {
            // ASCII non-control
            char c = (char)cp;
            bz_jser_raw(s, &c, 1);
        } else {
            // Multi-byte UTF-8 encode back
            char utf8[5] = {};
            int n = 0;
            if      (cp < 0x800)   { utf8[n++]=(char)(0xC0|(cp>>6));   utf8[n++]=(char)(0x80|(cp&0x3F)); }
            else if (cp < 0x10000) { utf8[n++]=(char)(0xE0|(cp>>12));  utf8[n++]=(char)(0x80|((cp>>6)&0x3F));  utf8[n++]=(char)(0x80|(cp&0x3F)); }
            else                   { utf8[n++]=(char)(0xF0|(cp>>18));  utf8[n++]=(char)(0x80|((cp>>12)&0x3F)); utf8[n++]=(char)(0x80|((cp>>6)&0x3F)); utf8[n++]=(char)(0x80|(cp&0x3F)); }
            bz_jser_raw(s, utf8, n);
        }
    }
    bz_jser_cstr(s, "\"");
}

// ISerializer method implementations ----------------------------------------

void bz_binser_write_int(void* serp, int64_t v) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        bz_jser_maybe_comma(s);
        char buf[32];
        int n = snprintf(buf, sizeof(buf), "%" PRId64, v);
        bz_jser_raw(s, buf, n);
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_INT);
    bz_binser_write_le64_impl(s, (uint64_t)v);
}

void bz_binser_write_uint(void* serp, uint64_t v) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        bz_jser_maybe_comma(s);
        char buf[32];
        int n = snprintf(buf, sizeof(buf), "%" PRIu64, v);
        bz_jser_raw(s, buf, n);
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_UINT);
    bz_binser_write_le64_impl(s, v);
}

void bz_binser_write_float(void* serp, double v) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // §2.15: NaN / ±Infinity → SerializationException.
        if (std::isnan(v) || std::isinf(v)) {
            bz_ser_throw("Non-finite float cannot be represented in JSON (§2.15)",
                         nullptr);
            return;
        }
        bz_jser_maybe_comma(s);
        // Print with enough precision to round-trip exactly.
        char buf[64];
        int n = snprintf(buf, sizeof(buf), "%.17g", v);
        bz_jser_raw(s, buf, n);
        bz_jser_mark_comma(s);
        return;
    }
    uint64_t bits;
    memcpy(&bits, &v, 8);
    bz_binser_write_byte_impl(s, BZ_BIN_FLOAT);
    bz_binser_write_le64_impl(s, bits);
}

// fix #665 / §2.14 / §9.8: WriteDecimal — wire format is 4×u32 LE (the
// bz.decimal struct layout: lo32, mid32, hi32, flags — same as .NET Decimal
// System.Decimal binary representation).  `val` is a ptr to a 16-byte
// {i32, i32, i32, i32} struct (codegen spills to an alloca, passes address).
void bz_binser_write_decimal(void* serp, void* val) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // §2.15: WriteDecimal → JSON number written without precision loss.
        bz_jser_maybe_comma(s);
        if (!val) {
            bz_jser_cstr(s, "0");
            bz_jser_mark_comma(s);
            return;
        }
        // bz_decimal_t layout: { lo32, mid32, hi32, flags }
        // flags bit31=sign, bits[16..23]=scale (0..28)
        // value = (hi32*2^64 + mid32*2^32 + lo32) / 10^scale  (with sign)
        uint32_t fields[4];
        memcpy(fields, val, sizeof(fields));
        uint32_t lo32   = fields[0];
        uint32_t mid32  = fields[1];
        uint32_t hi32   = fields[2];
        uint32_t flags  = fields[3];
        uint32_t scale  = (flags >> 16) & 0xFF;
        int      negative = (flags >> 31) & 1;

        // Reconstruct 96-bit mantissa as decimal string.
        // Use __uint128_t for the arithmetic.
        __uint128_t m = ((__uint128_t)hi32 << 64) |
                        ((__uint128_t)mid32 << 32) |
                        (__uint128_t)lo32;

        if (m == 0) {
            bz_jser_cstr(s, "0");
            bz_jser_mark_comma(s);
            return;
        }

        // Convert mantissa to decimal string (up to 29 digits + NUL).
        char digits[40] = {};
        int  ndigits = 0;
        __uint128_t tmp = m;
        while (tmp > 0) {
            digits[ndigits++] = (char)('0' + (int)(tmp % 10));
            tmp /= 10;
        }
        // digits is in reverse order; flip it.
        for (int a = 0, b = ndigits - 1; a < b; ++a, --b) {
            char t = digits[a]; digits[a] = digits[b]; digits[b] = t;
        }

        // Build the JSON number: [-] integer-part [. fraction-part]
        char out[64];
        int  olen = 0;
        if (negative) out[olen++] = '-';

        if (scale == 0) {
            // Pure integer.
            for (int i = 0; i < ndigits; ++i) out[olen++] = digits[i];
        } else {
            // ndigits with scale decimal places.
            int int_digits = ndigits - (int)scale;
            if (int_digits > 0) {
                for (int i = 0; i < int_digits; ++i) out[olen++] = digits[i];
                out[olen++] = '.';
                for (int i = int_digits; i < ndigits; ++i) out[olen++] = digits[i];
            } else {
                // Number is 0.000...digits (int_digits <= 0).
                out[olen++] = '0';
                out[olen++] = '.';
                int leading_zeros = -int_digits;
                for (int i = 0; i < leading_zeros; ++i) out[olen++] = '0';
                for (int i = 0; i < ndigits; ++i) out[olen++] = digits[i];
            }
        }
        bz_jser_raw(s, out, olen);
        bz_jser_mark_comma(s);
        return;
    }
    if (!val) {
        uint32_t zero = 0;
        bz_binser_write_byte_impl(s, BZ_BIN_DECIMAL);
        for (int i = 0; i < 4; ++i) bz_binser_write_le32_impl(s, zero);
        return;
    }
    uint32_t fields[4];
    memcpy(fields, val, sizeof(fields));
    bz_binser_write_byte_impl(s, BZ_BIN_DECIMAL);
    for (int i = 0; i < 4; ++i)
        bz_binser_write_le32_impl(s, fields[i]);
}

void bz_binser_write_bool(void* serp, int8_t v) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        bz_jser_maybe_comma(s);
        bz_jser_cstr(s, v ? "true" : "false");
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_BOOL);
    bz_binser_write_byte_impl(s, v ? 1 : 0);
}

void bz_binser_write_string(void* serp, void* strp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        bz_jser_maybe_comma(s);
        bz_jser_write_string_impl(s, strp);
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_STRING);
    if (!strp) {
        bz_binser_write_le32_impl(s, 0);
        return;
    }
    const auto* str = static_cast<const bz_string_struct*>(strp);
    if (str->width == 1) {
        bz_binser_write_utf8_bytes(s,
            static_cast<const char*>(str->data), str->len);
    } else {
        char* utf8 = bz_string_to_utf8z(strp);
        int64_t n = utf8 ? (int64_t)strlen(utf8) : 0;
        bz_binser_write_utf8_bytes(s, utf8 ? utf8 : "", n);
        free(utf8);
    }
}

void bz_binser_write_char(void* serp, int32_t codepoint) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // §2.15: WriteChar → one-character JSON string.
        // Synthesize a tiny bz_string_struct on the stack, reuse write_string_impl.
        uint8_t  tmp_data[5] = {};
        int64_t  tmp_len  = 1;
        uint8_t  tmp_width;
        uint32_t cp = (uint32_t)codepoint;
        if (cp <= 0xFF)       { tmp_data[0] = (uint8_t)cp; tmp_width = 1; }
        else if (cp <= 0xFFFF){ uint16_t v = (uint16_t)cp; memcpy(tmp_data, &v, 2); tmp_width = 2; }
        else                  { memcpy(tmp_data, &cp, 4); tmp_width = 4; }
        // Build a minimal bz_string_struct on the stack.
        uint8_t str_bytes[BZ_STRING_SIZEOF] = {};
        void* dp = tmp_data;
        memcpy(str_bytes,      &dp,       sizeof(void*));
        memcpy(str_bytes + 8,  &tmp_len,  sizeof(int64_t));
        str_bytes[16] = tmp_width;
        bz_jser_maybe_comma(s);
        bz_jser_write_string_impl(s, str_bytes);
        bz_jser_mark_comma(s);
        return;
    }
    char buf[4];
    int n = 0;
    uint32_t cp = (uint32_t)codepoint;
    if      (cp < 0x80)     { buf[n++] = (char)cp; }
    else if (cp < 0x800)    { buf[n++] = (char)(0xC0|(cp>>6));  buf[n++] = (char)(0x80|(cp&0x3F)); }
    else if (cp < 0x10000)  { buf[n++] = (char)(0xE0|(cp>>12)); buf[n++] = (char)(0x80|((cp>>6)&0x3F));  buf[n++] = (char)(0x80|(cp&0x3F)); }
    else                    { buf[n++] = (char)(0xF0|(cp>>18)); buf[n++] = (char)(0x80|((cp>>12)&0x3F)); buf[n++] = (char)(0x80|((cp>>6)&0x3F)); buf[n++] = (char)(0x80|(cp&0x3F)); }
    bz_binser_write_byte_impl(s, BZ_BIN_CHAR);
    bz_binser_write_utf8_bytes(s, buf, n);
}

void bz_binser_write_null(void* serp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        bz_jser_maybe_comma(s);
        bz_jser_cstr(s, "null");
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_NULL);
}

void bz_binser_begin_object(void* serp, int32_t field_count) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // §2.15: fieldCount is advisory for JSON — ignored.
        (void)field_count;
        // fix #687 / stdlib §2.15 MaxDepth: raise SerializationException when
        // nesting exceeds the configured max_depth.
        if (s->json.max_depth > 0 && s->json.depth >= s->json.max_depth) {
            bz_ser_throw("JSON nesting exceeds MaxDepth (stdlib §2.15, #687)", nullptr);
            return;
        }
        bz_jser_maybe_comma(s);
        bz_jser_cstr(s, "{");
        int nd = ++s->json.depth;
        if (nd < BZ_JSER_MAX_DEPTH) s->json.needs_comma[nd] = false;
        // §2.15 v0.139: if write_inline_tag left a pending tag, inject
        // `"$id":n` as the first (virtual) field inside this object.
        if (s->json_pending_tag_id > 0) {
            // fix #687: in indented mode add indent before the $id field too.
            if (s->json.indented) bz_jser_indent(s);
            char buf[32];
            int n = snprintf(buf, sizeof(buf), "\"$id\":%d", s->json_pending_tag_id);
            bz_jser_raw(s, buf, n);
            if (nd < BZ_JSER_MAX_DEPTH) s->json.needs_comma[nd] = true;
            s->json_pending_tag_id = 0;
        }
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_OBJECT);
    bz_binser_write_le32_impl(s, (uint32_t)field_count);
    // fix #9568: the object's fields are a new length-prefix level.
    bz_binser_field_levels_ensure(s, s->bin_field_depth + 1);
    s->bin_field_slot[++s->bin_field_depth] = -1;
}

// write_field_name: name is a bz_string* (void*)
void bz_binser_write_field_name(void* serp, void* name) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // For JSON: write comma+quote+field_name+":".
        // The comma logic: between fields in an object.
        int d = s->json.depth;
        if (d >= 0 && d < BZ_JSER_MAX_DEPTH && s->json.needs_comma[d]) {
            bz_jser_cstr(s, ",");
        }
        // fix #687: in indented mode, emit newline+indent before each field name.
        if (s->json.indented) {
            bz_jser_indent(s);
        }
        bz_jser_write_string_impl(s, name);
        if (s->json.indented) {
            bz_jser_cstr(s, ": ");  // space after colon for readability
        } else {
            bz_jser_cstr(s, ":");
        }
        // Reset the needs_comma flag (the value that follows is NOT preceded by comma).
        if (d >= 0 && d < BZ_JSER_MAX_DEPTH) s->json.needs_comma[d] = false;
        // fix #687: signal that the next maybe_comma call should skip the indent
        // (the value comes right after ": " on the same line).
        s->json.after_field_name = true;
        return;
    }
    // fix #9568 (stdlib §2.15, v0.360): the previous field's value at this
    // level is complete; write the name, then the LE32 length placeholder of
    // THIS field's value (backpatched by the next name / EndObject / ToBytes).
    bz_binser_field_levels_ensure(s, s->bin_field_depth);
    bz_binser_close_field(s);
    bz_binser_write_string(serp, name);
    s->bin_field_slot[s->bin_field_depth] = s->used;
    bz_binser_write_le32_impl(s, 0);
}

void bz_binser_end_object(void* serp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        int d = s->json.depth;
        --s->json.depth;
        // fix #687: in indented mode, emit newline+indent before closing brace.
        if (s->json.indented && d > 0) {
            // Only emit newline if there were any fields (needs_comma[d] is true
            // if at least one field was written).
            if (d >= 0 && d < BZ_JSER_MAX_DEPTH && s->json.needs_comma[d]) {
                bz_jser_indent(s);
            }
        }
        bz_jser_cstr(s, "}");
        // After the } the parent context needs a comma.
        bz_jser_mark_comma(s);
        return;
    }
    /* no trailer in binary format */
    // fix #9568: close the object's last field value and pop its level.
    bz_binser_close_field(s);
    if (s->bin_field_depth > 0) --s->bin_field_depth;
}

void bz_binser_begin_array(void* serp, int32_t element_count) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        (void)element_count;
        bz_jser_maybe_comma(s);
        bz_jser_cstr(s, "[");
        int nd = ++s->json.depth;
        if (nd < BZ_JSER_MAX_DEPTH) s->json.needs_comma[nd] = false;
        return;
    }
    bz_binser_write_byte_impl(s, BZ_BIN_ARRAY);
    bz_binser_write_le32_impl(s, (uint32_t)element_count);
}

void bz_binser_end_array(void* serp) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        int d = s->json.depth;
        --s->json.depth;
        // fix #687: in indented mode, emit newline+indent before closing bracket.
        if (s->json.indented && d > 0 &&
            d >= 0 && d < BZ_JSER_MAX_DEPTH && s->json.needs_comma[d]) {
            bz_jser_indent(s);
        }
        bz_jser_cstr(s, "]");
        bz_jser_mark_comma(s);
        return;
    }
    /* no trailer */
}

// ---------------------------------------------------------------------------
// §9.8 tier-3: identity-tag graph serialization helpers
// ---------------------------------------------------------------------------

// Return the tag_id already assigned to `ptr`, or 0 if not yet seen.
// Per §9.8: a tag_id of 0 means "first reach through an owning edge" (must be
// written inline); non-zero means "already written" (must be written as BZ_SER_REF).
int32_t bz_binser_graph_get_tag(void* serp, void* ptr) {
    if (!serp || !ptr) return 0;
    auto* s = static_cast<bz_binser_t*>(serp);
    for (int32_t i = 0; i < s->tag_count; ++i)
        if (s->tag_ptrs[i] == ptr)
            return i + 1;  // tag_id is 1-based
    return 0;
}

// Assign a new tag_id to `ptr` and return it.
// Called for the first owning reach of each object in a `serialized graph`.
int32_t bz_binser_graph_assign_tag(void* serp, void* ptr) {
    if (!serp || !ptr) return 0;
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->tag_count >= s->tag_cap) {
        int32_t newcap = s->tag_cap == 0 ? 16 : s->tag_cap * 2;
        // fix #1762 finding R5: same realloc anti-pattern as bz_binser_ensure,
        // same §31.4 posture. Returning 0 here would mean "not seen before" to
        // every caller, silently breaking §9.8 graph identity (the same object
        // would be re-emitted instead of back-referenced) rather than failing.
        void* tmp = realloc(s->tag_ptrs, (size_t)newcap * sizeof(void*));
        if (!tmp) bz_alloc_fail("serializer graph identity-tag table growth");
        s->tag_ptrs = static_cast<void**>(tmp);
        s->tag_cap  = newcap;
    }
    s->tag_ptrs[s->tag_count++] = ptr;
    return s->tag_count;  // 1-based tag_id
}

// Write BZ_SER_INLINE (0x01) + LE32 tag_id.  Precedes the inline object body.
// §2.15 v0.139 JSON form: emit `"$id":n,` as the first field inside the
// already-opened object (BeginObject was called just before this).
// The JSON depth/comma state is already pushed; we write the pseudo-field
// and set needs_comma so the first real field gets a comma.
void bz_binser_write_inline_tag(void* serp, int32_t tag_id) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (s->kind == 1) {
        // §2.15 v0.139 JSON: defer emission of `"$id":n` until begin_object is
        // called (which writes `{` first).  Storing here; begin_object injects it
        // as the first virtual field.  Writing here would precede `{` and produce
        // malformed JSON.
        s->json_pending_tag_id = tag_id;
        return;
    }
    bz_binser_write_byte_impl(s, BZ_SER_INLINE);
    bz_binser_write_le32_impl(s, (uint32_t)tag_id);
}

// Write BZ_SER_REF (0x02) + LE32 tag_id.  Used for back-edge / aliased references.
// §2.15 v0.139 JSON form: emit `{"$ref":n}` as a complete object value in place
// of the back-reference.  This is written at value position (after a field name
// or in an array), so we must handle the surrounding comma state.
//
// §9.8 cycle detection: tag_id=0 means the back-edge target was never registered
// as an owned component — it is the root object or an external object that forms
// a cycle.  Raise SerializationException instead of emitting a dangling $ref.
void bz_binser_write_ref_tag(void* serp, int32_t tag_id) {
    auto* s = static_cast<bz_binser_t*>(serp);
    if (tag_id <= 0) {
        bz_ser_throw("Cycle detected in serialized graph/cyclic object (§9.8)", nullptr);
        return;
    }
    if (s->kind == 1) {
        // JSON: {"$ref":n}
        // bz_jser_maybe_comma writes comma if needed at current depth;
        // bz_jser_mark_comma tells the parent a value was written.
        bz_jser_maybe_comma(s);
        char buf[40];
        int n = snprintf(buf, sizeof(buf), "{\"$ref\":%d}", tag_id);
        bz_jser_raw(s, buf, n);
        bz_jser_mark_comma(s);
        return;
    }
    bz_binser_write_byte_impl(s, BZ_SER_REF);
    bz_binser_write_le32_impl(s, (uint32_t)tag_id);
}

} // extern "C" (writer half)

// --- reader state -----------------------------------------------------------

// JSON deserializer state (used when kind == 1).
// The parser is a simple recursive-descent tokenizer.
// We track the nesting stack for the object/array depth counter.
#define BZ_JDER_MAX_DEPTH 64

// fix #9959 / stdlib §2.14, §2.15 (v0.361): the kinds of the OPEN JSON
// containers — 1 = object, 2 = array — innermost last.  `HasMoreElements()` is
// the end-of-container probe for the INNERMOST open container, so the probe
// must know whether it is inside an object or inside an array.  The binder's
// `in_object` flag cannot answer that (it is still true inside an array
// nested in an object), hence this stack.
#define BZ_JDER_CTR_OBJECT 1
#define BZ_JDER_CTR_ARRAY  2

struct bz_binder_t {
    // fix #8533 (§28.5, v0.357): the runtime type tag — word 0 is
    // bz_binder_vtable (see bz_binser_t).
    void*          vtable;
    const uint8_t* data;
    int64_t        len;
    int64_t        pos;
    int8_t         ignore_unknown;
    int32_t        fields_remaining;
    bool           in_object;
    int8_t         kind;  // 0 = binary, 1 = JSON, 2 = JSON+owns data
    // fix #687 / stdlib §2.15 JsonOptions:
    int8_t         allow_trailing_commas;  // tolerate trailing comma in JSON objects/arrays
    int32_t        max_depth;              // nesting guard (0 = unlimited)

    // fix #8129 / stdlib §2.15 (v0.355) "Errors": the JSON container nesting
    // depth.  A JSON value that appears INSIDE a container must be preceded by
    // the container's separator — ',' between elements or members, ':' before
    // a member's value, '[' before an array's first element — so a value that
    // directly follows another value is malformed input and raises
    // SerializationException.  A value at the TOP level of the stream may
    // follow another value with only whitespace between them: that is the
    // agent path's multi-value idiom ("the cursor may rest mid-stream for a
    // subsequent read, which is exactly how a multi-value stream is read",
    // stdlib §2.15 "Errors"), so the rule applies only below depth 1.
    // Incremented by bz_binder_begin_object / bz_binder_begin_array and
    // decremented by bz_binder_end_object / bz_binder_end_array.
    int32_t        json_depth;

    // §2.15 v0.139 JSON graph-identity: set to 1 when bz_binder_read_graph_marker
    // has already consumed the opening `{` of an inline object (and the `"$id":n,`
    // pseudo-field).  bz_binder_begin_object checks this flag and, when set,
    // skips re-reading `{` and starts the field count from the current position.
    int8_t  json_obj_preread;

    // fix #688 / stdlib §2.15: JSON position tracking — line/column for error messages.
    // Line and column are 1-based; updated by bz_jder_advance_tracking as characters
    // are consumed.  Only meaningful when kind >= 1 (JSON).
    int64_t json_line;  // current line (1-based)
    int64_t json_col;   // current column (1-based)

    // §9.8 tier-3: identity-tag→object table for `serialized graph` deserialize.
    // tag_ptrs[i]        = the constructed object pointer for tag_id (i+1).
    //                      NULL while the object is still in-progress (cycle marker).
    // tag_in_progress[i] = 1 while tag (i+1) is currently being constructed.
    // The table is allocated on first use.
    void**   tag_ptrs;
    int8_t*  tag_in_progress;
    int32_t  tag_count;  // slots allocated (capacity = tag_count; grows as needed)

    // §9.8 tier-4: polymorphic dispatch — preread field count.
    // Set by bz_binder_read_poly_discriminator after consuming the `$type` field;
    // the next bz_binder_begin_object call returns this value instead of reading
    // from the stream (the opening '{' and `$type` field have already been consumed).
    // For JSON: json_obj_preread is also set to 1 alongside this.
    int32_t  poly_preread_count;  // preread field count when poly_preread_active
    // §9.8 choice serialization (v0.200, #2046): a payload-free choice case has
    // ZERO remaining fields, so `poly_preread_count > 0` cannot gate the preread
    // (0 is indistinguishable from "unset").  This companion flag makes a preread
    // of 0 honoured: when set, the next bz_binder_begin_object returns
    // poly_preread_count (possibly 0) without re-reading the object header.
    int8_t   poly_preread_active;  // 0 = unset; 1 = preread_count is authoritative

    // #2349 / stdlib §2.15 (v0.360) *Facade faults*: a facade read is "driven
    // over a whole document", so remaining input after the root value raises
    // the document-exhaustion fault.  `whole_doc` is set only by the facade
    // (bz_binder_begin_document); the agent path never sets it and keeps its
    // multi-value idiom.  When set, the fault is raised the moment the ROOT
    // object/array closes -- inside the synthesized Deserialize, whose own
    // component-disposal scope then reclaims what it has read -- rather than
    // after the value has been bound.  `bin_depth` is the binary format's
    // container depth (JSON uses json_depth above).
    int8_t   whole_doc;
    int32_t  bin_depth;

    // fix #9568 / stdlib §2.15 (v0.360): every binary FIELD VALUE is
    // length-prefixed (see bz_binser_t::bin_field_slot).  ReadFieldName
    // consumes the prefix and records where the field's value ends, so
    // SkipValue can consume exactly that value -- "including any nested
    // object/array structure" -- with no schema.  `bin_field_off` is the
    // field's start (its name), the location of a strict-policy fault.
    int8_t   bin_value_pending;
    int64_t  bin_value_end;
    int64_t  bin_field_off;

    // fix #9959 / stdlib §2.14, §2.15 (v0.361): the OPEN JSON containers'
    // kinds (BZ_JDER_CTR_OBJECT / BZ_JDER_CTR_ARRAY), innermost last, and
    // their number.  `HasMoreElements()` answers for the innermost open
    // container, so it needs the kind; `json_depth` alone does not say
    // whether the innermost one is an object or an array.
    //
    // Only the AGENT-opened containers are recorded: the skip path's nested
    // containers are opened and closed inside `bz_jder_skip_value_impl`, so
    // they are never the innermost OPEN one when the probe runs.
    //
    // BZ_JDER_MAX_DEPTH entries cover every depth the default MaxDepth (64)
    // admits; deeper than that (MaxDepth = 0, "unlimited") the kind is
    // unknown and the probe answers from the shape alone.
    int32_t  json_ctr_depth;
    int8_t   json_ctr_kind[BZ_JDER_MAX_DEPTH];
};

static int bz_binder_read_byte_impl(bz_binder_t* d, uint8_t* out) {
    if (d->pos >= d->len) return 0;
    *out = d->data[d->pos++];
    return 1;
}

static int bz_binder_read_le32_impl(bz_binder_t* d, uint32_t* out) {
    if (d->pos + 4 > d->len) return 0;
    *out = ((uint32_t)d->data[d->pos+0])
         | ((uint32_t)d->data[d->pos+1] <<  8)
         | ((uint32_t)d->data[d->pos+2] << 16)
         | ((uint32_t)d->data[d->pos+3] << 24);
    d->pos += 4;
    return 1;
}

static int bz_binder_read_le64_impl(bz_binder_t* d, uint64_t* out) {
    if (d->pos + 8 > d->len) return 0;
    *out = 0;
    for (int i = 0; i < 8; ++i)
        *out |= ((uint64_t)d->data[d->pos+i]) << (8*i);
    d->pos += 8;
    return 1;
}

// fix #688 / §2.15: forward-declared here so bz_binder_read_bz_string (below,
// used before the definition at its usual spot near the other throw helpers)
// can raise on binary truncation the same way bz_binder_read_int/_uint/_float
// already do. Defined further down in this file.
static void bz_ser_throw_at_binary(const char* msg, int64_t offset);
// fix #9568: defined beside bz_binder_skip_value, used by ReadFieldName and
// the discriminator readers.
static int bz_binder_read_field_value_len(bz_binder_t* d, int64_t field_off);

// fix #9944 / stdlib §2.15 (v0.361): read the 1-byte VALUE KIND tag that
// precedes every binary value (see the BZ_BIN_* defines at the top of this
// file).  `want` is the tag the reader is positioned to accept; a mismatch is
// a malformed document (the stream does not hold the value the schema asks
// for) and raises.  `trunc_msg` is the truncation message for this value
// kind — it is the message the value's FIRST read raised before the tag
// existed, so a truncated document still names the value it was reading.
static int bz_binder_expect_tag(bz_binder_t* d, uint8_t want, const char* trunc_msg) {
    int64_t off = d->pos;
    uint8_t tag = 0;
    if (!bz_binder_read_byte_impl(d, &tag)) {
        bz_ser_throw_at_binary(trunc_msg, off);
        return 0;
    }
    if (tag != want) {
        bz_ser_throw_at_binary("Unexpected binary value kind (§2.15)", off);
        return 0;
    }
    return 1;
}

// Read a LE32-prefixed UTF-8 byte string and return a heap-allocated
// bz_string_struct* with adaptive-width code-point storage.
// Raises SerializationException (bz_ser_throw_at_binary) on truncated data —
// fix #2403 / stdlib §2.14/§2.15 (v0.235): a truncated length prefix or a
// length prefix whose declared byte count exceeds the remaining buffer is
// "malformed input" under the stdlib's Errors rule ("Malformed input ...
// raise SerializationException"; §2.15 also states the binary format "is
// length-prefixed", so an unsatisfiable length prefix is definitionally
// malformed) — exactly the same failure shape bz_binder_read_int/_uint/_float
// already raise on. Previously this returned nullptr silently, so a truncated
// string VALUE (via bz_binder_read_string), CHAR (bz_binder_read_char), or
// FIELD NAME/discriminator (the other callers below) looked like ordinary
// end-of-data instead of an error — the "worse than a leak" silent-data-loss
// defect in #2403, sharing its root cause with #2394's bool/decimal reports
// (see the fixes to bz_binder_read_bool/bz_binder_read_decimal below).
//
// #635: the bz_string `len` field is a CODE-POINT count, not a byte count.
// Previously this function set len=byte_len with width=1 (treating each byte as
// one code point).  For multi-byte UTF-8 strings (CJK, emoji, etc.) this created
// a length mismatch against the original string literal whose len=code_point_count;
// emitStringEq's length check then always returned false even for identical content.
//
// Fix: decode the UTF-8 bytes into code points, select the narrowest width that
// fits all code points (1/2/4, per §4.6 adaptive-width storage), allocate the data
// buffer at that width, and set len to the decoded code-point count.  This mirrors
// exactly what lowerStringLiteralConst() does at compile time.
//
// fix #9944 / stdlib §2.15 (v0.361): the RAW read — a LE32 length prefix and
// the UTF-8 bytes — with no value tag.  The tagged entry points are
// bz_binder_read_bz_string (a STRING value) and bz_binder_read_char (a CHAR
// value), which read the kind tag first.
static void* bz_binder_read_bz_string_raw(bz_binder_t* d) {
    // fix #2403 / §2.15: capture the start-of-value offset once, mirroring the
    // scalar readers and the object-header read above — both failure sites
    // below (truncated length prefix, truncated payload) report the same
    // start-of-field offset rather than the mid-read position.
    int64_t off = d->pos;
    uint32_t byte_len = 0;
    if (!bz_binder_read_le32_impl(d, &byte_len)) {
        bz_ser_throw_at_binary("Truncated binary input reading string length (§2.15)", off);
        return nullptr;
    }
    if (d->pos + (int64_t)byte_len > d->len) {
        bz_ser_throw_at_binary("Truncated binary input reading string data (§2.15)", off);
        return nullptr;
    }

    const uint8_t* src = d->data + d->pos;
    d->pos += (int64_t)byte_len;

    // --- pass 1: decode UTF-8 bytes → code points; determine count + max cp ---
    // Worst case: every byte is a single ASCII code point.
    uint32_t* cps = static_cast<uint32_t*>(malloc((size_t)byte_len * sizeof(uint32_t) + 4));
    if (!cps) return nullptr;
    int64_t ncp = 0;
    uint32_t max_cp = 0;
    int64_t i = 0;
    while (i < (int64_t)byte_len) {
        uint8_t b0 = src[i];
        uint32_t cp;
        int seq;
        if      (b0 < 0x80) { cp = b0;                    seq = 1; }
        else if (b0 < 0xC0) { cp = 0xFFFD; seq = 1; }  // unexpected continuation → replacement
        else if (b0 < 0xE0) { cp = b0 & 0x1F;            seq = 2; }
        else if (b0 < 0xF0) { cp = b0 & 0x0F;            seq = 3; }
        else                 { cp = b0 & 0x07;            seq = 4; }
        for (int k = 1; k < seq && i + k < (int64_t)byte_len; ++k)
            cp = (cp << 6) | (src[i + k] & 0x3F);
        i += seq;
        cps[ncp++] = cp;
        if (cp > max_cp) max_cp = cp;
    }

    // --- pass 2: select adaptive width (§4.6) ---
    uint8_t width = (max_cp <= 0xFF) ? 1 : (max_cp <= 0xFFFF) ? 2 : 4;

    // --- pass 3: allocate data buffer at selected width ---
    size_t data_bytes = (size_t)ncp * width + width; // +1 element NUL terminator
    uint8_t* buf = static_cast<uint8_t*>(malloc(data_bytes));
    if (!buf) { free(cps); return nullptr; }
    memset(buf + (size_t)ncp * width, 0, width); // NUL terminator
    for (int64_t j = 0; j < ncp; ++j) {
        if (width == 1)
            buf[j] = (uint8_t)cps[j];
        else if (width == 2) {
            uint16_t v = (uint16_t)cps[j];
            memcpy(buf + j * 2, &v, 2);
        } else {
            uint32_t v = cps[j];
            memcpy(buf + j * 4, &v, 4);
        }
    }
    free(cps);

    // --- build the bz_string header ---
    // Allocate a full BZ_STRING_SIZEOF (32-byte) object with rc initialized so
    // that bz_string_release works correctly (#550: deserialized field names are
    // passed to bz_string_release by generated code).
    uint8_t* strObj = static_cast<uint8_t*>(calloc(1, (size_t)BZ_STRING_SIZEOF));
    if (!strObj) { free(buf); return nullptr; }
    void* buf_ptr = buf;
    memcpy(strObj,      &buf_ptr, sizeof(void*));   // data
    memcpy(strObj + 8,  &ncp,     sizeof(int64_t)); // len = CODE-POINT count
    strObj[16] = width;                              // width
    bz_string_init_rc(strObj);  // #422: rc := 1 (producer's reference)
    return strObj;
}

// fix #9944 / stdlib §2.15 (v0.361): a STRING value — the kind tag, then the
// raw read.  The tag's truncation message is the string LENGTH's, which is
// what the pre-tag reader raised when the value's first bytes were missing.
static void* bz_binder_read_bz_string(bz_binder_t* d) {
    if (!bz_binder_expect_tag(d, BZ_BIN_STRING,
                              "Truncated binary input reading string length (§2.15)"))
        return nullptr;
    return bz_binder_read_bz_string_raw(d);
}

// Forward declarations needed by JSON helpers.
// (bz_decimal_t is defined in bezel_runtime.h — already included above)
extern "C" void bz_string_release(void* s);
// bz_decimal_parse_cstr: (text, out, ove_vtable, fe_vtable) — stores result in *out.
extern "C" void bz_decimal_parse_cstr(const char* s, bz_decimal_t* out,
                                       void* ove_vtable, void* fe_vtable);

// ---------------------------------------------------------------------------
// JSON deserializer helpers (kind == 1)
//
// §2.15 JSON read rules:
//   BeginObject → skip '{', return -1
//   ReadFieldName → read key string (unquote+unescape), skip ':'
//   SkipValue → skip one JSON value (any type, including nested {}/[])
//   EndObject → skip '}'
//   BeginArray → skip '[', return -1
//   HasMoreElements → the end-of-container probe for the innermost open
//     container: peek ']' for an array, '}' for an object (#9959)
//   EndArray → skip ']'
//   ReadInt/ReadUInt → parse JSON number as integer
//   ReadFloat → parse JSON number as double
//   ReadDecimal → parse JSON number as decimal
//   ReadBool → parse true/false
//   ReadString → parse JSON string value
//   ReadChar → parse JSON string, take first codepoint
//   TryReadNull → if next non-ws is "null", consume and return 1, else 0
//
// All read functions throw SerializationException on malformed input.
// ---------------------------------------------------------------------------

// fix #9959 / stdlib §2.14, §2.15 (v0.361): the open containers' kinds.
// `HasMoreElements()` is the end-of-container probe for the INNERMOST open
// container (object OR array), so the probe asks these helpers which kind the
// innermost open container is.  An object is pushed by BeginObject and popped
// by EndObject; an array by BeginArray / EndArray.  The skip path's nested
// containers are opened and closed inside bz_jder_skip_value_impl, so they
// never outlive the skip and are not recorded here.
static void bz_jder_ctr_push(bz_binder_t* d, int8_t kind) {
    if (d->json_ctr_depth < BZ_JDER_MAX_DEPTH) {
        d->json_ctr_kind[d->json_ctr_depth] = kind;
    }
    ++d->json_ctr_depth;
}

static void bz_jder_ctr_pop(bz_binder_t* d) {
    if (d->json_ctr_depth > 0) --d->json_ctr_depth;
}

// The innermost open container's kind: BZ_JDER_CTR_OBJECT / BZ_JDER_CTR_ARRAY,
// 0 when no container is open, and -1 when the nesting is deeper than the
// kind stack holds (MaxDepth = 0, "unlimited") — the caller then answers from
// the shape alone.
static int bz_jder_ctr_innermost(const bz_binder_t* d) {
    if (d->json_ctr_depth <= 0) return 0;
    if (d->json_ctr_depth > BZ_JDER_MAX_DEPTH) return -1;
    return d->json_ctr_kind[d->json_ctr_depth - 1];
}

// Skip whitespace; track newlines for line/column position (#688).
static void bz_jder_skip_ws(bz_binder_t* d) {
    while (d->pos < d->len) {
        uint8_t c = d->data[d->pos];
        if (c == '\n') {
            ++d->pos; ++d->json_line; d->json_col = 1;
        } else if (c == '\r') {
            ++d->pos;
            // CR-LF: absorb the LF together with the CR
            if (d->pos < d->len && d->data[d->pos] == '\n') ++d->pos;
            ++d->json_line; d->json_col = 1;
        } else if (c == ' ' || c == '\t') {
            ++d->pos; ++d->json_col;
        } else {
            break;
        }
    }
}

// Peek next non-ws character (does NOT advance pos).
// Returns -1 on end of input.
static int bz_jder_peek(bz_binder_t* d) {
    bz_jder_skip_ws(d);
    if (d->pos >= d->len) return -1;
    return d->data[d->pos];
}

// fix #688 / stdlib §2.15: compute the 1-based line+column at `pos` by scanning
// from the beginning of the input.  Called only on error paths.
static void bz_jder_line_col_at(const bz_binder_t* d, int64_t pos,
                                 int64_t* out_line, int64_t* out_col) {
    int64_t line = 1, col = 1;
    for (int64_t i = 0; i < pos && i < d->len; ) {
        uint8_t c = d->data[i++];
        if (c == '\n') { ++line; col = 1; }
        else if (c == '\r') {
            ++line; col = 1;
            if (i < d->len && d->data[i] == '\n') ++i; // skip LF of CRLF
        } else {
            ++col;
        }
    }
    *out_line = line;
    *out_col  = col;
}

// fix #2337 (stdlib §2.15 Errors, v0.360): record the fault location on the
// SerializationException bz_ser_throw just raised (the pending bz_exc). The
// slots hold the non-null encodings — Offset+1 at BZ_EXC_SER_OFFSET_OFFSET and
// the 1-based Line / Column at BZ_EXC_SER_LINE_OFFSET / _COLUMN_OFFSET — so a
// slot calloc left zero reads `null` (the write side never calls these, so all
// three are `null` there, as §2.15 requires).
static void bz_ser_set_json_location(int64_t line, int64_t col) {
    extern thread_local void* bz_exc;
    if (!bz_exc) return;
    int32_t l = (line > 0 && line <= INT32_MAX) ? (int32_t)line : 0;
    int32_t c = (col > 0 && col <= INT32_MAX) ? (int32_t)col : 0;
    memcpy((uint8_t*)bz_exc + BZ_EXC_SER_LINE_OFFSET, &l, sizeof(l));
    memcpy((uint8_t*)bz_exc + BZ_EXC_SER_COLUMN_OFFSET, &c, sizeof(c));
}
static void bz_ser_set_binary_location(int64_t offset) {
    extern thread_local void* bz_exc;
    if (!bz_exc || offset < 0) return;
    int64_t enc = offset + 1;
    memcpy((uint8_t*)bz_exc + BZ_EXC_SER_OFFSET_OFFSET, &enc, sizeof(enc));
}

// fix #688 / stdlib §2.15: build a positioned message and throw.
// For JSON: appends " at line L, column C".
// For binary: appends " at byte offset N".
// bz_ser_throw_at_json uses bz_jder_line_col_at so it is always accurate even
// when the error is detected mid-token (not after a skip_ws call).
static void bz_ser_throw_at_json(const char* msg, const bz_binder_t* d) {
    int64_t line = 1, col = 1;
    // Use current d->pos as the fault position.
    bz_jder_line_col_at(d, d->pos, &line, &col);
    // Format: "<msg> at line L, column C"
    char pos_buf[64];
    int n = snprintf(pos_buf, sizeof(pos_buf), " at line %lld, column %lld",
                     (long long)line, (long long)col);
    (void)n;
    size_t msg_len = msg ? strlen(msg) : 0;
    size_t pos_len = strlen(pos_buf);
    char* buf = static_cast<char*>(malloc(msg_len + pos_len + 1));
    if (msg_len > 0) memcpy(buf, msg, msg_len);
    memcpy(buf + msg_len, pos_buf, pos_len);
    buf[msg_len + pos_len] = '\0';
    bz_ser_throw(buf, nullptr);
    free(buf);
    // fix #2337 (stdlib §2.15 Errors, v0.360): "`SerializationException`
    // locates the fault through its declared surface — `Offset` for the binary
    // format, `Line`/`Column` for JSON; the other format's properties are
    // `null` on each instance". JSON stores Line / Column (1-based, so 0 stays
    // the null encoding) and leaves the Offset slot zero = null.
    bz_ser_set_json_location(line, col);
}

// fix #688 / stdlib §2.15: binary raise with byte-offset annotation.
static void bz_ser_throw_at_binary(const char* msg, int64_t offset) {
    char pos_buf[64];
    int n = snprintf(pos_buf, sizeof(pos_buf), " at byte offset %lld", (long long)offset);
    (void)n;
    size_t msg_len = msg ? strlen(msg) : 0;
    size_t pos_len = strlen(pos_buf);
    char* buf = static_cast<char*>(malloc(msg_len + pos_len + 1));
    if (msg_len > 0) memcpy(buf, msg, msg_len);
    memcpy(buf + msg_len, pos_buf, pos_len);
    buf[msg_len + pos_len] = '\0';
    bz_ser_throw(buf, nullptr);
    free(buf);
    // fix #2337 (stdlib §2.15 Errors, v0.360): the binary format locates the
    // fault by `Offset`; Line / Column stay zero = null.
    bz_ser_set_binary_location(offset);
}

// fix #2337 (stdlib §2.15 Errors, v0.360): locate a read fault the COMPILER
// raised (a missing / duplicate / unknown field, an undeclared case, a
// float-range overflow — Emitter::emitThrowSerReadFault) at the reader's
// current position, exactly as the runtime's own positioned raises do
// (bz_ser_throw_at_json / bz_ser_throw_at_binary): `Line`/`Column` for JSON,
// `Offset` for the binary format, the other format's properties left null.
extern "C" void bz_ser_locate_exc(void* exc, void* derp) {
    if (!exc || !derp) return;
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        int64_t line = 1, col = 1;
        bz_jder_line_col_at(d, d->pos, &line, &col);
        int32_t l = (line > 0 && line <= INT32_MAX) ? (int32_t)line : 0;
        int32_t c = (col > 0 && col <= INT32_MAX) ? (int32_t)col : 0;
        memcpy((uint8_t*)exc + BZ_EXC_SER_LINE_OFFSET, &l, sizeof(l));
        memcpy((uint8_t*)exc + BZ_EXC_SER_COLUMN_OFFSET, &c, sizeof(c));
    } else if (d->pos >= 0) {
        int64_t enc = d->pos + 1;
        memcpy((uint8_t*)exc + BZ_EXC_SER_OFFSET_OFFSET, &enc, sizeof(enc));
    }
}

// fix #2337 (stdlib §2.15 Errors, v0.360): the polymorphic `$type` and
// choice `$case` discriminator readers raise through this, so their faults are
// located like every other read fault — the reader's current position, as
// `Line`/`Column` (JSON) or `Offset` (binary).
static void bz_ser_throw_read(bz_binder_t* d, const char* msg, void* vt) {
    extern thread_local void* bz_exc;
    bz_ser_throw(msg, vt);
    bz_ser_locate_exc(bz_exc, d);
}

// Throw a SerializationException with position and return.
#define BZ_JDER_THROW(d, msg) do { \
    bz_ser_throw_at_json((msg), (d)); \
    return; \
} while(0)
#define BZ_JDER_THROW_V(d, msg, ret) do { \
    bz_ser_throw_at_json((msg), (d)); \
    return (ret); \
} while(0)

// ---------------------------------------------------------------------------
// fix #8129 / stdlib §2.15 (v0.355) "Errors": the JSON STRUCTURE rules.
//
//   "**Errors.** Malformed input, type mismatches (a `ReadInt` when the next
//   token is a string), and depth-limit violations raise
//   `SerializationException` (declared in `System.Serialization`). Trailing
//   data is the **whole-document** read forms' condition: the facades' reads
//   assert document exhaustion and raise it (above), while the agent path
//   deliberately leaves remaining input unread and never faults on it — the
//   cursor may rest mid-stream for a subsequent read, which is exactly how a
//   multi-value stream is read — and deserializer disposal never raises."
//
// §2.15 maps the token stream to JSON — RFC 8259 — whose grammar puts a
// VALUE in exactly three places: after ':' (a member's value), after ',' (a
// later element or member) and after '[' (an array's first element).  A
// value that directly follows another value — `{"V": 1 2}`, `[1 2]` — is
// therefore malformed input and must raise.
//
// The two helpers below implement that rule for the READ path (the SKIP path
// has always enforced it: bz_jder_skip_value_impl's object/array loops
// require ',' or the closing bracket after each value).
// ---------------------------------------------------------------------------

// The byte before `pos`, skipping whitespace backwards (the inverse of
// bz_jder_skip_ws).  Returns -1 when there is none (pos is at the very start
// of the input).
static int bz_jder_prev_nonspace(const bz_binder_t* d, int64_t pos) {
    while (pos > 0) {
        const uint8_t c = d->data[pos - 1];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { --pos; continue; }
        return (int)c;
    }
    return -1;
}

// Take the separator that precedes a JSON value at the current position.
//
// The separator itself (the ',') is CONSUMED here: the array-element path
// reads N elements back-to-back with no container-level call in between (the
// synthesized inline-array reader in LlvmBackend_Serialization.cpp), so the
// element separator has to be taken by the value reader.
//
// The position rules, per RFC 8259 (the JSON text §2.15 maps the token stream
// to):
//
//   * a ',' at the current position is the element/member separator.  It is
//     legal only where a VALUE has just been read — inside a container.  At
//     the top level of the stream there is no separator (the agent path's
//     multi-value idiom separates values with whitespace alone), and a ','
//     that follows '[' or ':' is a stray comma.
//   * otherwise the value must directly follow '[' (an array's first element),
//     ':' (an object member's value) or ',' (a separator already consumed by
//     the caller — bz_binder_try_read_null consumes the ',' so it can see the
//     "null" token that may follow it).
//
// Returns true when the position is a legal value position.  On a malformed
// position it raises SerializationException (located at the value) and returns
// false — and it NEVER raises over an exception that is already in flight
// (bz_ser_throw overwrites the thread-local bz_exc slot with no regard for
// what was there, orphaning the first exception object — the #8128 leak).
static bool bz_jder_take_value_separator(bz_binder_t* d) {
    extern thread_local void* bz_exc;
    if (bz_exc) return false;
    bz_jder_skip_ws(d);
    const int prev = bz_jder_prev_nonspace(d, d->pos);
    if (d->pos < d->len && d->data[d->pos] == ',') {
        // A ',' here separates two values.  It is legal only inside a
        // container, where a value has just been read — and never directly
        // after '[' or ':' (a stray comma).
        if (d->json_depth <= 0 || prev == '[' || prev == ':') {
            bz_ser_throw_at_json("Unexpected ',' in JSON (§2.15)", d);
            return false;
        }
        ++d->pos;                      // the element / member separator
        bz_jder_skip_ws(d);
        return true;
    }
    // The top level of the stream: values may follow one another with only
    // whitespace between them (the agent path's multi-value idiom).
    if (d->json_depth <= 0) return true;
    // Inside a container: the value must follow '[' (an array's first element),
    // ':' (an object member's value) or a ',' (already consumed by the
    // caller).  Anything else means the value directly follows another value
    // — malformed input.
    if (prev == '[' || prev == ':' || prev == ',') return true;
    bz_ser_throw_at_json("Expected ',' or ':' before a JSON value (§2.15)", d);
    return false;
}

// The member NAME position: a name must be preceded by '{' (the object's
// first member) or by ',' (a later one) — RFC 8259's object grammar.  A name
// that directly follows a member's VALUE (`{"V": 1 "W": 2}`) is malformed
// input.
//
// The ',' itself is consumed by bz_binder_read_field_name before the name is
// read, so the backward scan finds it.
static bool bz_jder_member_name_preceded_ok(const bz_binder_t* d) {
    const int prev = bz_jder_prev_nonspace(d, d->pos);
    return prev == '{' || prev == ',';
}

// Expect a specific character, skip ws first, advance pos.
// Returns true on success, throws otherwise.
static bool bz_jder_expect_char(bz_binder_t* d, char expected) {
    bz_jder_skip_ws(d);
    if (d->pos >= d->len) {
        bz_ser_throw_at_json("Unexpected end of JSON input (§2.15)", d);
        return false;
    }
    if ((char)d->data[d->pos] != expected) {
        bz_ser_throw_at_json("Unexpected JSON token (§2.15)", d);
        return false;
    }
    ++d->pos;
    return true;
}

// Decode a single UTF-8 codepoint from src[i..]; advance i.
// Returns the codepoint.
static uint32_t bz_jder_decode_utf8(const uint8_t* src, int64_t len, int64_t* i) {
    uint8_t b0 = src[*i];
    uint32_t cp;
    int seq;
    if      (b0 < 0x80) { cp = b0;        seq = 1; }
    else if (b0 < 0xC0) { cp = 0xFFFD;    seq = 1; }
    else if (b0 < 0xE0) { cp = b0 & 0x1F; seq = 2; }
    else if (b0 < 0xF0) { cp = b0 & 0x0F; seq = 3; }
    else                 { cp = b0 & 0x07; seq = 4; }
    for (int k = 1; k < seq && *i + k < len; ++k)
        cp = (cp << 6) | (src[*i + k] & 0x3F);
    *i += seq;
    return cp;
}

// Parse a JSON string value at current pos (which should be at '"').
// Returns a malloc'd array of uint32_t codepoints.
// *ncp_out receives the code-point count.
// Returns nullptr on malformed input (and has thrown).
static uint32_t* bz_jder_parse_string_cps(bz_binder_t* d, int64_t* ncp_out) {
    if (d->pos >= d->len || d->data[d->pos] != '"') {
        bz_ser_throw_at_json("Expected '\"' in JSON string (§2.15)", d);
        *ncp_out = 0;
        return nullptr;
    }
    ++d->pos;  // skip opening "

    // Collect codepoints into a growable buffer.
    int64_t cap = 32;
    int64_t n   = 0;
    uint32_t* cps = static_cast<uint32_t*>(malloc((size_t)cap * sizeof(uint32_t)));
    if (!cps) { bz_ser_throw_at_json("OOM in JSON string parse", d); *ncp_out=0; return nullptr; }

    while (d->pos < d->len) {
        uint8_t b = d->data[d->pos];
        if (b == '"') { ++d->pos; break; }  // end of string

        uint32_t cp;
        if (b == '\\') {
            ++d->pos;
            if (d->pos >= d->len) { free(cps); bz_ser_throw_at_json("Truncated JSON escape (§2.15)", d); *ncp_out=0; return nullptr; }
            uint8_t esc = d->data[d->pos++];
            switch (esc) {
            case '"':  cp = '"';  break;
            case '\\': cp = '\\'; break;
            case '/':  cp = '/';  break;
            case 'n':  cp = '\n'; break;
            case 'r':  cp = '\r'; break;
            case 't':  cp = '\t'; break;
            case 'b':  cp = '\b'; break;
            case 'f':  cp = '\f'; break;
            case 'u': {
                // \uXXXX — read 4 hex digits.
                if (d->pos + 4 > d->len) { free(cps); bz_ser_throw_at_json("Short \\uXXXX escape (§2.15)", d); *ncp_out=0; return nullptr; }
                uint32_t code = 0;
                for (int k = 0; k < 4; ++k) {
                    uint8_t hx = d->data[d->pos+k];
                    uint32_t nib;
                    if (hx >= '0' && hx <= '9')      nib = hx - '0';
                    else if (hx >= 'a' && hx <= 'f') nib = hx - 'a' + 10;
                    else if (hx >= 'A' && hx <= 'F') nib = hx - 'A' + 10;
                    else { free(cps); bz_ser_throw_at_json("Bad hex in \\uXXXX (§2.15)", d); *ncp_out=0; return nullptr; }
                    code = (code << 4) | nib;
                }
                d->pos += 4;
                cp = code;
                break;
            }
            default:
                free(cps); bz_ser_throw_at_json("Unknown JSON escape (§2.15)", d); *ncp_out=0; return nullptr;
            }
        } else {
            // Raw UTF-8 codepoint.
            cp = bz_jder_decode_utf8(d->data, d->len, &d->pos);
        }

        if (n >= cap) {
            cap *= 2;
            uint32_t* nc = static_cast<uint32_t*>(realloc(cps, (size_t)cap * sizeof(uint32_t)));
            if (!nc) { free(cps); bz_ser_throw_at_json("OOM in JSON string parse", d); *ncp_out=0; return nullptr; }
            cps = nc;
        }
        cps[n++] = cp;
    }
    *ncp_out = n;
    return cps;
}

// Convert a codepoint array to a bz_string_struct*.
static void* bz_jder_cps_to_bz_string(const uint32_t* cps, int64_t ncp) {
    uint32_t max_cp = 0;
    for (int64_t i = 0; i < ncp; ++i) if (cps[i] > max_cp) max_cp = cps[i];
    uint8_t width = (max_cp <= 0xFF) ? 1 : (max_cp <= 0xFFFF) ? 2 : 4;
    size_t data_bytes = (size_t)ncp * width + width;
    uint8_t* buf = static_cast<uint8_t*>(malloc(data_bytes));
    if (!buf) return nullptr;
    memset(buf + (size_t)ncp * width, 0, width);
    for (int64_t j = 0; j < ncp; ++j) {
        if (width == 1)       buf[j]      = (uint8_t)cps[j];
        else if (width == 2) { uint16_t v = (uint16_t)cps[j]; memcpy(buf + j*2, &v, 2); }
        else                 { uint32_t v = cps[j];            memcpy(buf + j*4, &v, 4); }
    }
    uint8_t* strObj = static_cast<uint8_t*>(calloc(1, (size_t)BZ_STRING_SIZEOF));
    if (!strObj) { free(buf); return nullptr; }
    void* bufp = buf;
    memcpy(strObj,      &bufp, sizeof(void*));
    memcpy(strObj + 8,  &ncp,  sizeof(int64_t));
    strObj[16] = width;
    bz_string_init_rc(strObj);
    return strObj;
}

// Parse a JSON string and return a bz_string_struct*.
static void* bz_jder_parse_string(bz_binder_t* d) {
    int64_t ncp = 0;
    uint32_t* cps = bz_jder_parse_string_cps(d, &ncp);
    if (!cps) return nullptr;
    void* str = bz_jder_cps_to_bz_string(cps, ncp);
    free(cps);
    return str;
}

// ---------------------------------------------------------------------------
// THE JSON NUMBER GRAMMAR — stdlib §2.15 (v0.355).
// ---------------------------------------------------------------------------
//
// stdlib §2.15, "JSON mapping":
//
//   "A *JSON number* is JSON's own number token (RFC 8259 §6): an optional
//   `-`, an integer part that is `0` or a nonzero digit followed by zero or
//   more digits, an optional fraction — a `.` and one or more digits — and an
//   optional exponent — `e` or `E`, an optional sign, and one or more digits.
//   Any other spelling of a number — `.5`, `5.`, `1.e3`, `+5`, `007`, `1_000`,
//   `0x1p3` — is malformed input (**Errors** below)."
//
// and stdlib §2.15, "Errors":
//
//   "**Errors.** Malformed input, type mismatches (a `ReadInt` when the next
//   token is a string), and depth-limit violations raise
//   `SerializationException` (declared in `System.Serialization`)."
//
// EVERY number read — int, uint, float and decimal — goes through the ONE
// scanner below, so a token that is not a JSON number is malformed input and
// raises SerializationException AT THE NUMBER, and a token that IS a JSON
// number but does not fit the reader's type is a type mismatch and raises
// SerializationException too (also at the number).
//
// Before this scanner the four readers each had their own ad-hoc scan, and
// every one of them was a SUFFIX test or nothing at all: they accepted a bare
// point (".5"), a leading "+", a leading zero followed by a digit ("007") and
// any non-numeric junk ("nope") as a number, reading them as 0.  The float
// reader's suffix test also read ONE BYTE BEFORE ITS BUFFER when the token
// carried no digits at all (the token length was 0, so `buf[len - 1]` was
// `buf[-1]`).  #7340.

// What a JSON number scan found.
struct bz_jder_num {
    int64_t start;        // the token's first byte offset
    int64_t len;          // the token's length in bytes
    int64_t suffix_pos;   // the offset of the token's first byte AFTER its
                          // integer part (the '.' or the 'e'/'E'); -1 when the
                          // token is an integer
    bool    negative;     // the token carried a leading '-'
    bool    has_fraction; // the token carried a '.'
    bool    has_exponent; // the token carried an 'e'/'E'
};

// The outcome of a JSON number scan.
enum bz_jder_num_kind {
    BZ_JDER_NUM_OK = 0,       // a JSON number was scanned
    BZ_JDER_NUM_NOT_A_NUMBER, // the cursor is not on a number at all
    BZ_JDER_NUM_MALFORMED     // it starts like one but breaks the grammar
};

// Scan the JSON number token at the cursor.  The cursor is expected to be ON
// the token's first byte (whitespace already skipped).  On success the
// token's text range and shape are returned and the cursor is advanced past
// the token; on failure the cursor is left where it was, so the fault is
// located AT THE NUMBER.
static enum bz_jder_num_kind bz_jder_scan_number(bz_binder_t* d,
                                                 struct bz_jder_num* out) {
    const int64_t start = d->pos;
    int64_t p = d->pos;
    bool negative = false;
    bool has_fraction = false;
    bool has_exponent = false;

    if (p >= d->len) return BZ_JDER_NUM_NOT_A_NUMBER;
    if (d->data[p] == '-') {
        // An optional '-', then the integer part.
        negative = true;
        ++p;
    } else if (d->data[p] < '0' || d->data[p] > '9') {
        // Not a number at all: a letter, '"', '}', '+', '.', ...
        return BZ_JDER_NUM_NOT_A_NUMBER;
    }
    // The integer part: `0`, or a nonzero digit followed by zero or more digits.
    if (p >= d->len || d->data[p] < '0' || d->data[p] > '9')
        return BZ_JDER_NUM_MALFORMED;  // no integer part ("-", "-x")
    if (d->data[p] == '0') {
        ++p;
        // A leading zero may not be followed by a digit ("007").
        if (p < d->len && d->data[p] >= '0' && d->data[p] <= '9')
            return BZ_JDER_NUM_MALFORMED;
    } else {
        while (p < d->len && d->data[p] >= '0' && d->data[p] <= '9') ++p;
    }
    // The optional fraction: a '.' and one or more digits.
    const int64_t suffix_pos = p;
    if (p < d->len && d->data[p] == '.') {
        has_fraction = true;
        ++p;
        const int64_t frac_start = p;
        while (p < d->len && d->data[p] >= '0' && d->data[p] <= '9') ++p;
        if (p == frac_start) return BZ_JDER_NUM_MALFORMED;  // no digit after the point
    }
    // The optional exponent: 'e'/'E', an optional sign, and one or more digits.
    if (p < d->len && (d->data[p] == 'e' || d->data[p] == 'E')) {
        has_exponent = true;
        ++p;
        if (p < d->len && (d->data[p] == '+' || d->data[p] == '-')) ++p;
        const int64_t exp_start = p;
        while (p < d->len && d->data[p] >= '0' && d->data[p] <= '9') ++p;
        if (p == exp_start) return BZ_JDER_NUM_MALFORMED;  // no digit in the exponent
    }
    // The token must END here.  In a JSON text a number is followed by
    // whitespace, by a structural character (',', '}', ']') or by nothing; any
    // other byte is trailing junk ("1_000", "0x1p3", "1abc"), which makes the
    // whole document malformed — RFC 8259 §6 has no such continuation.
    if (p < d->len) {
        const uint8_t c = d->data[p];
        const bool delimiter = (c == ',' || c == '}' || c == ']' ||
                                c == ' ' || c == '\t' || c == '\n' || c == '\r');
        if (!delimiter) return BZ_JDER_NUM_MALFORMED;
    }
    out->start = start;
    out->len = p - start;
    out->suffix_pos = suffix_pos;
    out->negative = negative;
    out->has_fraction = has_fraction;
    out->has_exponent = has_exponent;
    d->pos = p;
    return BZ_JDER_NUM_OK;
}

// A NUL-terminated copy of a JSON number token.
// stdlib §2.15 (v0.355): "ReadFloat reads a JSON number of ANY LENGTH" and
// "ReadDecimal reads only a JSON number with no exponent, of any length", so
// the copy is NOT length-capped: a token too long for the stack buffer is
// copied to the heap.
struct bz_jder_token {
    bz_jder_token(const uint8_t* data, int64_t start, int64_t len) {
        if (len < (int64_t)sizeof(stack)) {
            memcpy(stack, data + start, (size_t)len);
            stack[len] = '\0';
            buf = stack;
            return;
        }
        char* h = static_cast<char*>(malloc((size_t)len + 1));
        if (!h) { stack[0] = '\0'; buf = stack; return; }
        memcpy(h, data + start, (size_t)len);
        h[len] = '\0';
        buf = h;
        heap = true;
    }
    ~bz_jder_token() { if (heap) free(buf); }
    bz_jder_token(const bz_jder_token&) = delete;
    bz_jder_token& operator=(const bz_jder_token&) = delete;
    const char* c_str() const { return buf; }
    char stack[128];
    char* buf = stack;
    bool heap = false;
};

// Skip one complete JSON value at current pos (after ws skip).
// Used by SkipValue (unknown-field policy).
//
// fix #8128 / stdlib §2.15 (v0.355) "Errors": the skip path must raise AT
// MOST ONE exception.  bz_ser_throw stores the exception object in the
// thread-local bz_exc slot and RETURNS (the generated code checks the slot
// after the call), so a raise that happens while another one is already in
// flight OVERWRITES the slot with no regard for what was there: the first
// exception object — and its own heap-allocated Message string — is orphaned
// (leaked), and the caller observes the second, less specific diagnostic.
// The nested-failure paths below therefore PROPAGATE the failure (they return
// without raising again) instead of carrying on and raising a second time.
// This mirrors the pending-check idiom used elsewhere in this file (the
// `if (bz_exc) return ...;` guards in bz_binder_read_poly_discriminator /
// bz_binder_read_case_discriminator, #2427 / #2432).
static void bz_jder_skip_value(bz_binder_t* d);

static void bz_jder_skip_value_impl(bz_binder_t* d) {
    extern thread_local void* bz_exc;
    int c = bz_jder_peek(d);
    if (c < 0) { bz_ser_throw_at_json("Unexpected end in JSON skip (§2.15)", d); return; }

    if (c == '"') {
        // String: parse and discard.
        int64_t ncp = 0;
        uint32_t* cps = bz_jder_parse_string_cps(d, &ncp);
        // fix #8128: a null result means bz_jder_parse_string_cps raised
        // (malformed string / OOM) — the exception is already in flight, so
        // return without raising again.
        if (!cps) return;
        free(cps);
    } else if (c == '{') {
        ++d->pos;  // skip '{'
        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == '}') { ++d->pos; return; }
        while (true) {
            bz_jder_skip_ws(d);
            // key
            int64_t ncp = 0;
            uint32_t* cps = bz_jder_parse_string_cps(d, &ncp);
            // fix #8128: a failed key parse has already raised; do not raise a
            // second time over it (which would orphan the first exception).
            if (!cps) return;
            free(cps);
            if (!bz_jder_expect_char(d, ':')) return;   // raised inside
            bz_jder_skip_value(d);
            // fix #8128: a nested failure has already raised; propagate it.
            if (bz_exc) return;
            bz_jder_skip_ws(d);
            if (d->pos >= d->len) { bz_ser_throw_at_json("Truncated JSON object in skip (§2.15)", d); return; }
            if (d->data[d->pos] == ',') { ++d->pos; continue; }
            if (d->data[d->pos] == '}') { ++d->pos; return; }
            bz_ser_throw_at_json("Expected ',' or '}' in JSON object skip (§2.15)", d);
            return;
        }
    } else if (c == '[') {
        ++d->pos;  // skip '['
        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == ']') { ++d->pos; return; }
        while (true) {
            bz_jder_skip_value(d);
            // fix #8128: a nested failure has already raised; propagate it
            // instead of raising "Expected ',' or ']'" over it.
            if (bz_exc) return;
            bz_jder_skip_ws(d);
            if (d->pos >= d->len) { bz_ser_throw_at_json("Truncated JSON array in skip (§2.15)", d); return; }
            if (d->data[d->pos] == ',') { ++d->pos; continue; }
            if (d->data[d->pos] == ']') { ++d->pos; return; }
            bz_ser_throw_at_json("Expected ',' or ']' in JSON array skip (§2.15)", d);
            return;
        }
    } else if (c == 't' || c == 'f' || c == 'n') {
        // true / false / null
        const uint8_t* kw = d->data + d->pos;
        if (c == 't' && d->pos + 4 <= d->len && memcmp(kw, "true",  4) == 0) d->pos += 4;
        else if (c == 'f' && d->pos + 5 <= d->len && memcmp(kw, "false", 5) == 0) d->pos += 5;
        else if (c == 'n' && d->pos + 4 <= d->len && memcmp(kw, "null",  4) == 0) d->pos += 4;
        else { bz_ser_throw_at_json("Unknown JSON keyword in skip (§2.15)", d); }
    } else if (c == '-' || (c >= '0' && c <= '9')) {
        // A number: the SAME grammar the typed readers use (stdlib §2.15's
        // "JSON mapping" — a JSON number is JSON's own number token, RFC 8259
        // §6).  The skip path used to consume digits, an optional point and an
        // optional exponent with no check at all, so an unknown field's value
        // could be a malformed number ("01", ".5", "1e") and the document was
        // still read.
        struct bz_jder_num num;
        if (bz_jder_scan_number(d, &num) != BZ_JDER_NUM_OK) {
            bz_ser_throw_at_json("JSON number is malformed (§2.15)", d);
            return;
        }
    } else {
        bz_ser_throw_at_json("Unexpected JSON token in skip (§2.15)", d);
    }
}

static bool bz_jder_enter_container(bz_binder_t* d);

static void bz_jder_skip_value(bz_binder_t* d) {
    // fix #9508 (stdlib §2.15, v0.360): a skipped value (an unknown field under
    // IgnoreUnknownFields) is still input the reader nests into, so its
    // containers count against `JsonOptions.MaxDepth` exactly as a read one's
    // do (bz_jder_enter_container) — the nesting guard is not bypassed by
    // putting the deep structure in a field the target does not declare. This
    // wrapper is the skip path's only recursion point, so each nested `{`/`[`
    // passes through here once.
    const int c = bz_jder_peek(d);
    const bool container = (c == '{' || c == '[');
    if (container && !bz_jder_enter_container(d)) return;  // raised inside
    bz_jder_skip_value_impl(d);
    if (container && d->json_depth > 0) --d->json_depth;
}

// Parse a JSON number as a 64-bit integer.
// Advances pos past the number. Throws on non-number token.
static int64_t bz_jder_parse_int(bz_binder_t* d) {
    // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
    // grammar allows one (after ':', after ',' or after '[').
    if (!bz_jder_take_value_separator(d)) return 0;
    if (d->pos >= d->len) {
        bz_ser_throw_at_json("Expected JSON number, got end of input (§2.15)", d);
        return 0;
    }
    struct bz_jder_num num;
    const enum bz_jder_num_kind kind = bz_jder_scan_number(d, &num);
    if (kind == BZ_JDER_NUM_NOT_A_NUMBER) {
        // Not a number at all — this reader's own wording, unchanged.
        bz_ser_throw_at_json("Expected JSON integer (§2.15)", d);
        return 0;
    }
    if (kind == BZ_JDER_NUM_MALFORMED) {
        // stdlib §2.15 (v0.355), "Errors": malformed input raises
        // SerializationException, located at the number.
        bz_ser_throw_at_json("JSON number is malformed (§2.15)", d);
        return 0;
    }
    // §2.15 (v0.355): "ReadInt and ReadUInt read only such a number [a JSON
    // number with no fraction and no exponent], so one with a fraction or an
    // exponent (5.0, 1e3, 5.9) is a type mismatch and raises
    // SerializationException located at the number, whatever its value."
    if (num.has_fraction || num.has_exponent) {
        d->pos = num.suffix_pos;  // the fault stays at the '.'/'e', as before
        bz_ser_throw_at_json("JSON integer cannot have fraction or exponent (§2.15)", d);
        return 0;
    }
    const int64_t numlen = num.len;
    if (numlen > 20) { bz_ser_throw_at_json("JSON integer overflow (§2.15)", d); return 0; }
    char buf[24] = {};
    memcpy(buf, d->data + num.start, (size_t)numlen);
    errno = 0;
    int64_t result = strtoll(buf, nullptr, 10);
    // §2.15 (v0.314, fix #5400): strtoll saturates to LONG_MAX/MIN on overflow
    // and sets ERANGE.  Detect this so 9223372036854775808 into long raises
    // SerializationException instead of returning a wrong value.
    if (errno == ERANGE) {
        bz_ser_throw_at_json("JSON integer overflow (§2.15)", d);
        return 0;
    }
    return result;
}

static uint64_t bz_jder_parse_uint(bz_binder_t* d) {
    // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
    // grammar allows one (after ':', after ',' or after '[').
    if (!bz_jder_take_value_separator(d)) return 0;
    if (d->pos >= d->len) {
        bz_ser_throw_at_json("Expected JSON unsigned integer (§2.15)", d);
        return 0;
    }
    struct bz_jder_num num;
    const enum bz_jder_num_kind kind = bz_jder_scan_number(d, &num);
    if (kind == BZ_JDER_NUM_NOT_A_NUMBER) {
        bz_ser_throw_at_json("Expected JSON unsigned integer (§2.15)", d);
        return 0;
    }
    if (kind == BZ_JDER_NUM_MALFORMED) {
        bz_ser_throw_at_json("JSON number is malformed (§2.15)", d);
        return 0;
    }
    // §2.15 (v0.355): a negative number is outside ulong's range, so it raises
    // ("a number read by ... ReadUInt [whose value lies] outside ulong's (-1
    // respectively) raises SerializationException located at the number").
    if (num.negative) {
        bz_ser_throw_at_json("Expected JSON unsigned integer (§2.15)", d);
        return 0;
    }
    if (num.has_fraction || num.has_exponent) {
        d->pos = num.suffix_pos;  // the fault stays at the '.'/'e', as before
        bz_ser_throw_at_json("JSON unsigned integer cannot have fraction or exponent (§2.15)", d);
        return 0;
    }
    const int64_t numlen = num.len;
    if (numlen > 20) { bz_ser_throw_at_json("JSON uint overflow (§2.15)", d); return 0; }
    char buf[24] = {};
    memcpy(buf, d->data + num.start, (size_t)numlen);
    errno = 0;
    uint64_t result = strtoull(buf, nullptr, 10);
    // §2.15 (v0.314, fix #5400): strtoull saturates to ULONG_MAX on overflow and
    // sets ERANGE.  Detect this so 18446744073709551616 into ulong raises
    // SerializationException instead of returning a wrong value.
    if (errno == ERANGE) {
        bz_ser_throw_at_json("JSON uint overflow (§2.15)", d);
        return 0;
    }
    return result;
}

static double bz_jder_parse_float(bz_binder_t* d) {
    // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
    // grammar allows one (after ':', after ',' or after '[').
    if (!bz_jder_take_value_separator(d)) return 0.0;
    if (d->pos >= d->len) {
        bz_ser_throw_at_json("Expected JSON number (float), got end of input (§2.15)", d);
        return 0.0;
    }
    struct bz_jder_num num;
    const enum bz_jder_num_kind kind = bz_jder_scan_number(d, &num);
    if (kind == BZ_JDER_NUM_NOT_A_NUMBER) {
        // stdlib §2.15 (v0.355): a fragment that is not a JSON number is
        // malformed input — "Any other spelling of a number — `.5`, `5.`,
        // `1.e3`, `+5`, `007`, `1_000`, `0x1p3` — is malformed input".
        bz_ser_throw_at_json("Expected JSON number (§2.15)", d);
        return 0.0;
    }
    if (kind == BZ_JDER_NUM_MALFORMED) {
        bz_ser_throw_at_json("JSON number is malformed (§2.15)", d);
        return 0.0;
    }
    // The grammar has already proved the token IS a JSON number, so the text
    // handed to strtod is a number and strtod consumes all of it.
    const bz_jder_token tok(d->data, num.start, num.len);
    double v = strtod(tok.c_str(), nullptr);
    // §2.15 (v0.314, fix #5200/#5369): a JSON number whose rounded value
    // is not finite raises SerializationException.
    if (!std::isfinite(v)) {
        bz_ser_throw_at_json("JSON float is not finite (§2.15)", d);
        return 0.0;
    }
    return v;
}

// Parse a JSON number as a decimal, returns a pointer to a thread-local bz_decimal_t.
// §2.15: "WriteDecimal produces a JSON number written without precision loss."
static void* bz_jder_parse_decimal(bz_binder_t* d) {
    // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
    // grammar allows one (after ':', after ',' or after '[').
    if (!bz_jder_take_value_separator(d)) return nullptr;
    if (d->pos >= d->len) {
        bz_ser_throw_at_json("Expected JSON decimal number, got end of input (§2.15)", d);
        return nullptr;
    }
    struct bz_jder_num num;
    const enum bz_jder_num_kind kind = bz_jder_scan_number(d, &num);
    if (kind == BZ_JDER_NUM_NOT_A_NUMBER) {
        bz_ser_throw_at_json("Expected JSON decimal number (§2.15)", d);
        return nullptr;
    }
    if (kind == BZ_JDER_NUM_MALFORMED) {
        bz_ser_throw_at_json("JSON number is malformed (§2.15)", d);
        return nullptr;
    }
    // §2.15 (v0.355): "ReadDecimal reads only a JSON number with no exponent,
    // of any length: one with an exponent (1e3, 1.5E-2, 1e0) is a type
    // mismatch and raises SerializationException located at the number,
    // whatever its value, as at ReadInt".  The scan used to stop at the
    // fraction, so the exponent was never even read — "1e3" read as 1.
    if (num.has_exponent) {
        d->pos = num.suffix_pos;  // the fault is at the exponent
        bz_ser_throw_at_json("JSON decimal cannot have an exponent (§2.15)", d);
        return nullptr;
    }
    // Use a thread-local buffer for the result (same pattern as bz_binder_read_decimal).
    static thread_local uint32_t jdec_buf[4];
    memset(jdec_buf, 0, sizeof(jdec_buf));
    // §2.15 (v0.355): "a number whose value, so rounded, lies outside
    // decimal's range (79228162514264337593543950335.5) raises
    // SerializationException located at the number".  The parse runs with
    // SENTINEL vtables so an out-of-range value is OBSERVABLE: the parser
    // stores its failure in the pending-exception slot (bz_exc), which the
    // codegen would otherwise raise as a foreign exception type.  The
    // sentinel object is discarded and the slot restored before the
    // SerializationException is raised.
    const bz_jder_token tok(d->data, num.start, num.len);
    unsigned char sentinel = 0;
    extern thread_local void* bz_exc;
    void* prev_exc = bz_exc;
    bz_exc = nullptr;
    bz_decimal_parse_cstr(tok.c_str(), reinterpret_cast<bz_decimal_t*>(jdec_buf),
                          &sentinel, &sentinel);
    if (bz_exc) {
        free(bz_exc);
        bz_exc = prev_exc;
        bz_ser_throw_at_json("JSON decimal is out of range (§2.15)", d);
        return nullptr;
    }
    bz_exc = prev_exc;
    return jdec_buf;
}

extern "C" {

void* bz_binder_alloc(const uint8_t* data, int64_t len, int8_t ignore_unknown) {
    auto* d = static_cast<bz_binder_t*>(calloc(1, sizeof(bz_binder_t)));
    d->vtable = (void*)bz_binder_vtable;
    d->data             = data;
    d->len              = len;
    d->pos              = 0;
    d->ignore_unknown   = ignore_unknown;
    d->kind             = 0;  // binary
    return d;
}

// JSON deserializer: data is a UTF-8 JSON byte span (borrowed from caller).
void* bz_jder_alloc(const uint8_t* data, int64_t len, int8_t ignore_unknown) {
    auto* d = static_cast<bz_binder_t*>(calloc(1, sizeof(bz_binder_t)));
    d->vtable = (void*)bz_binder_vtable;
    d->data                  = data;
    d->len                   = len;
    d->pos                   = 0;
    d->ignore_unknown        = ignore_unknown;
    d->allow_trailing_commas = 0;
    d->max_depth             = 64;
    d->kind                  = 1;  // JSON
    d->json_line             = 1;  // fix #688: 1-based position tracking
    d->json_col              = 1;
    return d;
}

// fix #687 / stdlib §2.15 JsonOptions: JSON deserializer with full options.
void* bz_jder_alloc_opts(const uint8_t* data, int64_t len,
                          int8_t ignore_unknown, int8_t allow_trailing_commas,
                          int32_t max_depth) {
    auto* d = static_cast<bz_binder_t*>(calloc(1, sizeof(bz_binder_t)));
    d->vtable = (void*)bz_binder_vtable;
    d->data                  = data;
    d->len                   = len;
    d->pos                   = 0;
    d->ignore_unknown        = ignore_unknown;
    d->allow_trailing_commas = allow_trailing_commas;
    d->max_depth             = (max_depth > 0) ? max_depth : 64;
    d->kind                  = 1;  // JSON
    d->json_line             = 1;  // fix #688: 1-based position tracking
    d->json_col              = 1;
    return d;
}

// JSON deserializer from an owned malloc'd NUL-terminated UTF-8 string.
// Takes ownership of `utf8z`; frees it in bz_binder_free.
// Used by new JsonDeserializer(string) codegen path.
void* bz_jder_alloc_str(char* utf8z, int64_t len, int8_t ignore_unknown) {
    auto* d = static_cast<bz_binder_t*>(calloc(1, sizeof(bz_binder_t)));
    d->vtable = (void*)bz_binder_vtable;
    d->data                  = reinterpret_cast<const uint8_t*>(utf8z);
    d->len                   = len;
    d->pos                   = 0;
    d->ignore_unknown        = ignore_unknown;
    d->allow_trailing_commas = 0;
    d->max_depth             = 64;
    d->kind                  = 2;  // JSON + owns data (free on bz_binder_free)
    d->json_line             = 1;  // fix #688: 1-based position tracking
    d->json_col              = 1;
    return d;
}

// fix #687 / stdlib §2.15 JsonOptions: JSON deserializer from owned string with options.
void* bz_jder_alloc_str_opts(char* utf8z, int64_t len,
                              int8_t ignore_unknown, int8_t allow_trailing_commas,
                              int32_t max_depth) {
    auto* d = static_cast<bz_binder_t*>(calloc(1, sizeof(bz_binder_t)));
    d->vtable = (void*)bz_binder_vtable;
    d->data                  = reinterpret_cast<const uint8_t*>(utf8z);
    d->len                   = len;
    d->pos                   = 0;
    d->ignore_unknown        = ignore_unknown;
    d->allow_trailing_commas = allow_trailing_commas;
    d->max_depth             = (max_depth > 0) ? max_depth : 64;
    d->kind                  = 2;  // JSON + owns data (free on bz_binder_free)
    d->json_line             = 1;  // fix #688: 1-based position tracking
    d->json_col              = 1;
    return d;
}

// The deserializer's tables and owned input, shared by the typed free below
// and the vtable Dispose slot (fix #8533). Idempotent.
static void bz_binder_release_contents(bz_binder_t* d) {
    free(d->tag_ptrs);
    free(d->tag_in_progress);
    d->tag_ptrs = nullptr;
    d->tag_in_progress = nullptr;
    if (d->kind == 2) {
        // Owns the UTF-8 string buffer (allocated by bz_string_to_utf8z).
        free(const_cast<uint8_t*>(d->data));
        d->data = nullptr;
        d->len = 0;
        d->pos = 0;
    }
}

void bz_binder_free(void* derp) {
    if (!derp) return;
    auto* d = static_cast<bz_binder_t*>(derp);
    bz_binder_release_contents(d);
    free(d);
}

// stdlib §2.15 *Facade faults* (v0.360, #2349): the one-shot facades'
// DOCUMENT-EXHAUSTION assertion: "after the root value completes, remaining
// non-whitespace input raises SerializationException from the facade read
// itself". It is the facade's own condition, and the agent path never runs
// it ("its cursor may rest mid-stream for a subsequent read"). Only the
// facade bodies (`Json.Parse`/`ParseOwned`, `Binary.Parse`/`ParseOwned`)
// call it, after the recognized `T.Deserialize(d)` factory returns.
//
// JSON skips the RFC 8259 whitespace (space, HT, LF, CR: bz_jder_skip_ws)
// before it looks. The binary format has no whitespace, so any byte left
// over is trailing data. A read that has already raised is not
// re-raised over: bz_ser_throw would orphan the exception in flight (the
// #8128 leak shape).
void bz_binder_assert_exhausted(void* derp) {
    extern thread_local void* bz_exc;
    if (!derp || bz_exc) return;
    auto* d = static_cast<bz_binder_t*>(derp);
    d->whole_doc = 0;  // the check below is the last one this read makes
    if (d->kind >= 1) {
        bz_jder_skip_ws(d);
        if (d->pos < d->len)
            bz_ser_throw_at_json(
                "Trailing data after the JSON document (§2.15)", d);
        return;
    }
    if (d->pos < d->len)
        bz_ser_throw_at_binary(
            "Trailing data after the binary document (§2.15)",
            d->pos);
}

// #2349 / stdlib §2.15 (v0.360): arm the whole-document check for a facade
// read (see bz_binder_t::whole_doc).  The facade still calls
// bz_binder_assert_exhausted after the root value, which covers a scalar
// root (no container to close) and is a no-op once the root's close has
// already checked.
void bz_binder_begin_document(void* derp) {
    if (!derp) return;
    static_cast<bz_binder_t*>(derp)->whole_doc = 1;
}

// The ROOT container of an armed facade read has just closed: assert
// exhaustion now, while the synthesized Deserialize that is reading it can
// still reclaim its components on the fault (§2.15 *Facade faults*).
static void bz_binder_root_closed(bz_binder_t* d, int32_t depth) {
    if (d->whole_doc && depth == 0) bz_binder_assert_exhausted(d);
}

// fix #8533 (§28.4 step 2 / §28.5 / §28.11, v0.357): bz_binder_vtable's
// Dispose slot — bz_binder_free minus the struct's own free, which the
// caller's reclaim step owns.
void bz_binder_obj_dispose(void* derp) {
    if (derp) bz_binder_release_contents(static_cast<bz_binder_t*>(derp));
}

// The ToString slot: §8.5's default, the qualified type name (`kind` 0 is
// the binary deserializer, 1 and 2 the JSON one).
void* bz_binder_obj_tostring(void* derp) {
    static const char bin[] = "System.BinaryDeserializer";
    static const char json[] = "System.JsonDeserializer";
    if (derp && static_cast<bz_binder_t*>(derp)->kind >= 1)
        return bz_make_string(json, (int64_t)(sizeof(json) - 1));
    return bz_make_string(bin, (int64_t)(sizeof(bin) - 1));
}

int64_t bz_binder_read_int(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) return bz_jder_parse_int(d);
    // fix #688 / stdlib §2.15: binary truncation → byte offset in message.
    int64_t off = d->pos;
    // fix #9944 / stdlib §2.15 (v0.361): the value's kind tag precedes the
    // payload; without it a nullable value's payload could be mistaken for a
    // null marker (see the BZ_BIN_* defines).
    if (!bz_binder_expect_tag(d, BZ_BIN_INT,
                              "Truncated binary input reading int (§2.15)"))
        return 0;
    uint64_t v = 0;
    if (!bz_binder_read_le64_impl(d, &v)) {
        bz_ser_throw_at_binary("Truncated binary input reading int (§2.15)", off);
    }
    return (int64_t)v;
}

uint64_t bz_binder_read_uint(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) return bz_jder_parse_uint(d);
    int64_t off = d->pos;
    if (!bz_binder_expect_tag(d, BZ_BIN_UINT,
                              "Truncated binary input reading uint (§2.15)"))
        return 0;
    uint64_t v = 0;
    if (!bz_binder_read_le64_impl(d, &v)) {
        bz_ser_throw_at_binary("Truncated binary input reading uint (§2.15)", off);
    }
    return v;
}

double bz_binder_read_float(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) return bz_jder_parse_float(d);
    int64_t off = d->pos;
    if (!bz_binder_expect_tag(d, BZ_BIN_FLOAT,
                              "Truncated binary input reading float (§2.15)"))
        return 0.0;
    uint64_t bits = 0;
    if (!bz_binder_read_le64_impl(d, &bits)) {
        bz_ser_throw_at_binary("Truncated binary input reading float (§2.15)", off);
    }
    double v;
    memcpy(&v, &bits, 8);
    return v;
}

// fix #665 / §2.14 / §9.8: ReadDecimal — reads 4×u32 LE (16 bytes) from the
// wire.  Returns a pointer to a thread-local static 16-byte buffer holding the
// decoded {lo32, mid32, hi32, flags} struct (the bz.decimal layout).  The
// caller (codegen) loads the struct from this pointer immediately (no ownership
// transfer; the buffer is overwritten on the next call).
void* bz_binder_read_decimal(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) return bz_jder_parse_decimal(d);
    static thread_local uint32_t dec_buf[4];
    // fix #2394 / §2.15 (v0.235): each of the 4 LE32 words was read unchecked,
    // so a truncated wire silently left the tail word(s) zeroed instead of
    // raising — e.g. cutting the flags word zeroes the decimal's scale,
    // turning 3.14m into the wrong value 314m with NO exception (silent data
    // corruption, not just a missing-value default). Mirror bz_binder_read_int
    // /_uint/_float: report the offset of the decimal's first byte, matching
    // the "off = start of this value" convention used there and in
    // bz_binder_read_bz_string above.
    int64_t off = d->pos;
    if (!bz_binder_expect_tag(d, BZ_BIN_DECIMAL,
                              "Truncated binary input reading decimal (§2.15)"))
        return dec_buf;
    for (int i = 0; i < 4; ++i) {
        uint32_t v = 0;
        if (!bz_binder_read_le32_impl(d, &v)) {
            bz_ser_throw_at_binary("Truncated binary input reading decimal (§2.15)", off);
            return dec_buf;  // pending exception; caller's emitPendingCheck() discards this
        }
        dec_buf[i] = v;
    }
    return dec_buf;
}

int8_t bz_binder_read_bool(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
        // grammar allows one (after ':', after ',' or after '[').
        if (!bz_jder_take_value_separator(d)) return 0;
        if (d->pos + 4 <= d->len && memcmp(d->data + d->pos, "true", 4) == 0) {
            d->pos += 4; return 1;
        }
        if (d->pos + 5 <= d->len && memcmp(d->data + d->pos, "false", 5) == 0) {
            d->pos += 5; return 0;
        }
        bz_ser_throw_at_json("Expected JSON bool (§2.15)", d);
        return 0;
    }
    // fix #2394 / §2.15 (v0.235): the byte read was unchecked, so truncation
    // silently returned the default `false` instead of raising — mirror
    // bz_binder_read_int/_uint/_float (and the JSON branch above, which
    // already throws on its own malformed-input shape).
    int64_t off = d->pos;
    if (!bz_binder_expect_tag(d, BZ_BIN_BOOL,
                              "Truncated binary input reading bool (§2.15)"))
        return 0;
    uint8_t b = 0;
    if (!bz_binder_read_byte_impl(d, &b)) {
        bz_ser_throw_at_binary("Truncated binary input reading bool (§2.15)", off);
    }
    return b ? 1 : 0;
}

// Returns a newly-allocated bz_string_struct* (caller owns).
void* bz_binder_read_string(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
        // grammar allows one (after ':', after ',' or after '[').
        if (!bz_jder_take_value_separator(d)) return nullptr;
        return bz_jder_parse_string(d);
    }
    return bz_binder_read_bz_string(d);
}

int32_t bz_binder_read_char(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // Parse a one-character JSON string.
        // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
        // grammar allows one (after ':', after ',' or after '[').
        if (!bz_jder_take_value_separator(d)) return 0;
        int64_t ncp = 0;
        uint32_t* cps = bz_jder_parse_string_cps(d, &ncp);
        if (!cps) return 0;
        uint32_t cp = (ncp > 0) ? cps[0] : 0;
        free(cps);
        return (int32_t)cp;
    }
    // fix #9944 / stdlib §2.15 (v0.361): a CHAR value carries its own kind
    // tag (the writer writes the character's UTF-8 bytes under the CHAR tag,
    // not under the STRING tag), then the raw LE32-length-prefixed bytes.
    if (!bz_binder_expect_tag(d, BZ_BIN_CHAR,
                              "Truncated binary input reading string length (§2.15)"))
        return 0;
    auto* str = static_cast<bz_string_struct*>(
        bz_binder_read_bz_string_raw(d));
    if (!str || str->len == 0) {
        if (str) { free(str->data); free(str); }
        return 0;
    }
    const uint8_t* u = static_cast<const uint8_t*>(str->data);
    uint32_t cp;
    if      (u[0] < 0x80) { cp = u[0]; }
    else if (u[0] < 0xE0) { cp = ((u[0]&0x1F)<<6)  | (u[1]&0x3F); }
    else if (u[0] < 0xF0) { cp = ((u[0]&0x0F)<<12) | ((u[1]&0x3F)<<6) | (u[2]&0x3F); }
    else                  { cp = ((u[0]&0x07)<<18)  | ((u[1]&0x3F)<<12) | ((u[2]&0x3F)<<6) | (u[3]&0x3F); }
    free(str->data);
    free(str);
    return (int32_t)cp;
}

int8_t bz_binder_try_read_null(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // fix #8129 / stdlib §2.15: a value may only appear where RFC 8259's
        // grammar allows one (after ':', after ',' or after '[').  `null` is a
        // value, so it takes the separator like any other; when the token
        // turns out not to be "null" the caller reads the real value at the
        // position the separator left behind.
        if (!bz_jder_take_value_separator(d)) return 0;
        if (d->pos + 4 <= d->len && memcmp(d->data + d->pos, "null", 4) == 0) {
            d->pos += 4; return 1;
        }
        return 0;
    }
    // fix #9944 / stdlib §2.15 (v0.361): the binary null is the NULL value
    // TAG, so the decision is exact: the old encoding wrote the null as a
    // bare 0x00 byte and decided "null vs value" by peeking one byte, so any
    // value whose first payload byte was 0x00 was read back as null
    // (`long? = 6000000000L`, `double? = 3.5`, `bool? = false`, `byte? = 0`).
    // The tag is not consumed when it is not the null tag: the value's own
    // reader consumes it.
    if (d->pos >= d->len) return 0;
    if (d->data[d->pos] == BZ_BIN_NULL) { d->pos++; return 1; }
    return 0;
}

// Count the number of top-level key-value pairs in a JSON object starting
// right after '{' at current pos.  Does NOT advance d->pos.
// Used to pre-count fields so the synthesized for-loop runs the right number
// of times.  The actual parsing is done field-by-field in ReadFieldName.
static int32_t bz_jder_count_object_fields(bz_binder_t* d) {
    // Save pos, scan forward, restore.
    int64_t saved = d->pos;

    int32_t count = 0;
    int     depth = 1;  // we are inside the opening '{'

    bz_jder_skip_ws(d);
    if (d->pos < d->len && d->data[d->pos] == '}') {
        d->pos = saved;
        return 0;
    }

    // Count comma-separated key-value pairs at depth 1.
    // We need a proper scan because values can be nested objects/arrays.
    while (d->pos < d->len && depth > 0) {
        uint8_t c = d->data[d->pos];
        if (c == '"') {
            // String: skip over it.
            ++d->pos;
            while (d->pos < d->len) {
                uint8_t s = d->data[d->pos++];
                if (s == '\\') { if (d->pos < d->len) ++d->pos; }
                else if (s == '"') break;
            }
        } else if (c == '{' || c == '[') {
            ++depth; ++d->pos;
        } else if (c == '}' || c == ']') {
            --depth;
            if (depth == 0) { ++d->pos; break; }
            ++d->pos;
        } else if (c == ':' && depth == 1) {
            // The ':' that separates key from value at the top level.
            ++d->pos;
            count++;  // each ':' at depth 1 = one field.
        } else {
            ++d->pos;
        }
    }

    // fix #688 / §2.15: if we exhausted input without closing '}', the JSON is
    // truncated.  Throw at current position (before restoring), so
    // bz_ser_throw_at_json reports the correct end-of-input location.
    if (depth > 0) {
        bz_ser_throw_at_json("Truncated JSON: unexpected end of input inside object (§2.15)", d);
        d->pos = saved;
        return -1;
    }

    d->pos = saved;
    return count;
}

// fix #9508 (stdlib §2.15, v0.360): the READ side of `JsonOptions.MaxDepth` —
// "nesting guard; 64 when no options are passed" — and §2.15 Errors: "Malformed
// input, a type mismatch, a missing required field, or a depth-limit violation
// raises `SerializationException`". The guard counts the same way the writer's
// (bz_binser_begin_object: `depth >= max_depth` BEFORE the container opens), so
// MaxDepth = N admits N nested containers, the root object or array being the
// first, on both sides. A JSON container is entered only through here (the
// skip path included: bz_jder_skip_value). Returns
// false (with the fault raised, positioned at the opening bracket) when the
// container would exceed the limit.
static bool bz_jder_enter_container(bz_binder_t* d) {
    if (d->max_depth > 0 && d->json_depth >= d->max_depth) {
        bz_ser_throw_at_json("JSON nesting exceeds MaxDepth (stdlib §2.15)", d);
        return false;
    }
    ++d->json_depth;
    return true;
}

int32_t bz_binder_begin_object(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);

    // §9.8 tier-4 polymorphic / choice ($case): poly_preread_count is set by
    // bz_binder_read_poly_discriminator / bz_binder_read_case_discriminator after
    // consuming '{' and the "$type"/"$case" field.  Use it directly without
    // reading the stream again.  The active flag (not `count > 0`) gates the
    // preread so a ZERO remaining-field count — a payload-free choice case — is
    // honoured (§9.8, #2046).
    if (d->poly_preread_active) {
        int32_t n = d->poly_preread_count;
        d->poly_preread_count = 0;
        d->poly_preread_active = 0;
        d->in_object = true;
        // For JSON: json_obj_preread is already set to 1 by
        // bz_binder_read_poly_discriminator ('{' already consumed).
        if (d->kind >= 1) {
            d->json_obj_preread = 0;  // already cleared (we return n directly)
            // fix #8129: the object is open; fix #9508: MaxDepth guard.
            if (!bz_jder_enter_container(d)) return -1;
            bz_jder_ctr_push(d, BZ_JDER_CTR_OBJECT);  // fix #9959
        } else {
            ++d->bin_depth;           // #2349: the object is open
        }
        return n;
    }

    if (d->kind >= 1) {
        // §2.15: for JSON we pre-count fields so the synthesized for-loop runs
        // the right number of times.  The loop is: idx in [0, fieldCount), and
        // each iteration calls ReadFieldName + dispatch + SkipValue/ReadXxx.
        //
        // §2.15 v0.139 graph-identity: bz_binder_read_graph_marker may have
        // already consumed the `{` and the `"$id":n,` pseudo-field, leaving the
        // position just after the comma.  In that case json_obj_preread=1 and we
        // must NOT read `{` again; we just count the remaining real fields.
        if (d->json_obj_preread) {
            d->json_obj_preread = 0;
            d->in_object = true;
            // fix #8129: the object is open; fix #9508: MaxDepth guard.
            if (!bz_jder_enter_container(d)) return -1;
            bz_jder_ctr_push(d, BZ_JDER_CTR_OBJECT);  // fix #9959
            int32_t cnt = bz_jder_count_object_fields(d);
            return cnt;
        }
        // fix #8129 / stdlib §2.15: the object is a VALUE, so it may only
        // appear where RFC 8259's grammar allows one (after ':', after ','
        // or after '[') — and the ',' that separates it from a previous
        // element is taken here.
        if (!bz_jder_take_value_separator(d)) return -1;
        if (d->pos >= d->len || d->data[d->pos] != '{') {
            bz_ser_throw_at_json("Expected '{' in JSON object (§2.15)", d);
            return -1;
        }
        // fix #9508: MaxDepth guard, positioned at the '{'.
        if (!bz_jder_enter_container(d)) return -1;
        ++d->pos;  // skip '{'
        d->in_object = true;            // fix #8129: the object is open
        bz_jder_ctr_push(d, BZ_JDER_CTR_OBJECT);  // fix #9959
        int32_t cnt = bz_jder_count_object_fields(d);
        return cnt;
    }
    // fix #688 / §2.15: binary truncation → report byte offset.
    int64_t off = d->pos;
    // fix #9944 / stdlib §2.15 (v0.361): the object's kind tag precedes the
    // field count.
    if (!bz_binder_expect_tag(d, BZ_BIN_OBJECT,
                              "Truncated binary input at object header (§2.15)"))
        return -1;
    uint32_t cnt = 0;
    if (!bz_binder_read_le32_impl(d, &cnt)) {
        bz_ser_throw_at_binary("Truncated binary input at object header (§2.15)", off);
        return -1;
    }
    d->in_object = true;
    ++d->bin_depth;  // #2349: the object is open
    return (int32_t)cnt;
}

// Returns a newly-allocated bz_string* for the field name.
// JSON: skip ws, check if next char is '}' (object end → return null to signal
// the loop to stop).  Otherwise parse "key": and return the key string.
// The synthesized deserialization loop uses the returned count from BeginObject
// (-1 for JSON) and the loop iterates until... wait, the synthesized loop uses
// the returned field count from begin_object to drive the for-loop.
// For JSON, the returned count is -1. This means the loop would run -1 times
// which is 0 (since LLVM compiles `idx < -1` as always false with signed ints).
//
// This is a problem: the synthesized loop is `for idx in [0, fieldCount)`.
// For JSON with fieldCount=-1, the loop body never runs.
//
// SOLUTION: For JSON mode, we return the actual number of fields in the object.
// But we don't know it in advance. Instead, we must change the loop termination.
//
// §2.15: "consumers use ReadFieldName() driven by the object's textual extent".
// This means the synthesized loop must be driven by HasMoreFields() for JSON.
// But the current synthesis emitters emit a counted for-loop.
//
// ARCHITECTURAL NOTE: The current synthesis uses a counted for-loop
//   idx = 0; while (idx < fieldCount) { readFieldName(); dispatch; idx++; }
// For JSON, fieldCount=-1 makes the loop run 0 times (signed comparison: 0 < -1 is false).
//
// To fix this without changing the synthesis emitters, we count the fields
// in BeginObject for JSON: parse {, then pre-scan to count key-value pairs.
// But that requires two passes over the JSON.
//
// Alternative: return a large count (e.g., INT32_MAX) and detect end-of-object
// in ReadFieldName (return null = loop stops via the null-check in emitClassDeserialize).
// The record deserializer also checks: the loop header terminates on `idx < fieldCount`.
//
// Better: BeginObject for JSON pre-scans the object to count fields.
// This is O(n) but correct and simple.
//
// Actually, looking at emitRecordDeserialize more carefully: after the loop
// runs, EndObject is called. If fieldCount=-1 and the loop doesn't run,
// then EndObject is called immediately. For JSON, EndObject would consume '}'.
// But we haven't consumed any fields. This leaves the object unparsed.
//
// FINAL DECISION: bz_binder_begin_object for JSON does a lightweight pre-scan
// to count top-level key-value pairs. We save the start position, count,
// then restore the position so the normal read path proceeds from '{'.
// Actually simpler: scan forward counting ',' at depth 1, return count+1
// if non-empty, 0 if empty.
//
// This is the cleanest approach that keeps synthesis unchanged.
void* bz_binder_read_field_name(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        bz_jder_skip_ws(d);
        // Skip comma between fields (present for field N>0).
        // The comma is NOT present before the first field.
        if (d->pos < d->len && d->data[d->pos] == ',') {
            ++d->pos;
            bz_jder_skip_ws(d);
        }
        // fix #9959 / stdlib §2.14, §2.15 (v0.361): the closing '}' is the
        // OBJECT'S END, not a truncated name.  §2.14 declares
        // `method ReadFieldName(): string;` — a non-nullable string — so a
        // read past the last member raises a SerializationException that
        // names the construct ("the object ended; check HasMoreElements()
        // before ReadFieldName()") instead of handing the caller a null it
        // cannot represent (a null string is a SEGV in the caller's hands).
        // The synthesized path is unaffected: its loop is COUNTED (the JSON
        // field count is pre-scanned by bz_jder_count_object_fields), so it
        // never asks for a name the object does not have.
        if (d->pos < d->len && d->data[d->pos] == '}') {
            bz_ser_throw_at_json(
                "The JSON object ended; check HasMoreElements() before ReadFieldName() (§2.15)",
                d);
            return nullptr;
        }
        // Truncated input: the name cannot be read either (the input ended
        // before the object did).  §2.15: "Malformed input ... raises
        // SerializationException".
        if (d->pos >= d->len) {
            bz_ser_throw_at_json("Unexpected end of JSON input (§2.15)", d);
            return nullptr;
        }
        // fix #8129 / stdlib §2.15: a member name may only appear where RFC
        // 8259's object grammar allows one — right after '{' (the first
        // member) or after ',' (a later one).  A name that directly follows a
        // member's VALUE (`{"V": 1 "W": 2}`) is malformed input and raises
        // SerializationException.  (A stray VALUE where a name is expected —
        // `{"V": 1, 2}` — is rejected by the name parse itself, which raises
        // "Expected '\"' in JSON string (§2.15)".)
        if (!bz_jder_member_name_preceded_ok(d)) {
            bz_ser_throw_at_json("Expected ',' or '{' before a JSON object member (§2.15)", d);
            return nullptr;
        }
        // Parse the key string.
        void* key = bz_jder_parse_string(d);
        if (!key) return nullptr;
        // Skip ':'.
        if (!bz_jder_expect_char(d, ':')) {
            bz_string_release(key);
            return nullptr;
        }
        return key;
    }
    // fix #9568: the name, then its value's length prefix.
    int64_t field_off = d->pos;
    void* name = bz_binder_read_bz_string(d);
    if (!name) return nullptr;
    if (!bz_binder_read_field_value_len(d, field_off)) {
        bz_string_release(name);
        return nullptr;
    }
    return name;
}

// fix #9568 (stdlib §2.15, v0.360): consume the LE32 length prefix that
// follows a binary field name and record where the field's value ends.  A
// truncated prefix is malformed input (the same shape as
// bz_binder_read_bz_string's prefix fault); returns 0 with the exception
// raised.  A prefix that declares more bytes than remain is NOT checked here:
// a field that is then READ reports its own truncation at the value (the
// value readers' located faults, #2403), and SkipValue checks it before
// skipping.
static int bz_binder_read_field_value_len(bz_binder_t* d, int64_t field_off) {
    int64_t off = d->pos;
    uint32_t vlen = 0;
    if (!bz_binder_read_le32_impl(d, &vlen)) {
        bz_ser_throw_at_binary(
            "Truncated binary input reading field value length (§2.15)", off);
        return 0;
    }
    d->bin_value_pending = 1;
    d->bin_value_end = d->pos + (int64_t)vlen;
    d->bin_field_off = field_off;
    return 1;
}

// skip_value: advance past one value at current position.
void bz_binder_skip_value(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // §2.15: SkipValue — unknown field; if ignore_unknown=0 → raise.
        if (!d->ignore_unknown) {
            bz_ser_throw_at_json("Unknown field in JSON input (§2.15)", d);
            return;
        }
        bz_jder_skip_ws(d);
        bz_jder_skip_value(d);
        return;
    }
    // fix #9509 (stdlib §2.15 *Unknown-field policy*, v0.360): "A field
    // present in the input that matches no declared component of the target
    // type is, by default, a SerializationException" -- strictness "lives
    // entirely in the deserializer's configuration", exactly as the JSON
    // branch above.  The binary branch never raised: it skipped a guessed
    // length and the read went on.
    if (!d->ignore_unknown) {
        bz_ser_throw_at_binary("Unknown field in binary input (§2.15)",
                               d->bin_value_pending ? d->bin_field_off : d->pos);
        return;
    }
    // fix #9568: lenient -- consume exactly the field's length-prefixed value.
    if (!d->bin_value_pending) {
        bz_ser_throw_at_binary(
            "SkipValue: no binary field value to skip (§2.15)", d->pos);
        return;
    }
    d->bin_value_pending = 0;
    if (d->bin_value_end > d->len) {
        bz_ser_throw_at_binary(
            "Truncated binary input skipping a field value (§2.15)", d->pos);
        return;
    }
    d->pos = d->bin_value_end;
}

void bz_binder_end_object(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        extern thread_local void* bz_exc;
        // Skip ws and consume '}'.
        bz_jder_skip_ws(d);
        // §2.15 JsonOptions.AllowTrailingCommas: a trailing comma immediately
        // before '}' is legal when allow_trailing_commas is set, and an error
        // when it is not.
        if (d->pos < d->len && d->data[d->pos] == ',') {
            if (!d->allow_trailing_commas) {
                bz_ser_throw_at_json("Trailing comma in JSON object (§2.15)", d);
                d->in_object = false;
                if (d->json_depth > 0) --d->json_depth;
                bz_jder_ctr_pop(d);  // fix #9959
                return;
            }
            ++d->pos;  // skip trailing comma
            bz_jder_skip_ws(d);
        }
        if (d->pos < d->len && d->data[d->pos] == '}') {
            ++d->pos;
            d->in_object = false;
            if (d->json_depth > 0) --d->json_depth;
            bz_jder_ctr_pop(d);  // fix #9959
            bz_binder_root_closed(d, d->json_depth);  // #2349
            return;
        }
        // fix #8129 / stdlib §2.15: the object must be closed by '}'.  A member
        // value that is followed by anything else — a stray value
        // (`{"V": 1 2}`), a missing '}' — is malformed input and raises
        // SerializationException ("Malformed input … raise
        // SerializationException").  The raise is suppressed when an exception
        // is already in flight (the truncated-input path raises inside
        // bz_jder_count_object_fields): bz_ser_throw overwrites the
        // thread-local bz_exc slot with no regard for what was there, so a
        // second raise would orphan (leak) the first exception object — the
        // #2427 / #8128 pattern.
        if (!bz_exc) {
            bz_ser_throw_at_json("Expected '}' in JSON object (§2.15)", d);
        }
        d->in_object = false;
        if (d->json_depth > 0) --d->json_depth;
        bz_jder_ctr_pop(d);  // fix #9959
        return;
    }
    d->in_object = false;
    d->fields_remaining = 0;
    if (d->bin_depth > 0) --d->bin_depth;
    bz_binder_root_closed(d, d->bin_depth);  // #2349
}

int32_t bz_binder_begin_array(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // fix #8129 / stdlib §2.15: the array is a VALUE, so it may only
        // appear where RFC 8259's grammar allows one (after ':', after ','
        // or after '[') — and the ',' that separates it from a previous
        // element is taken here.
        if (!bz_jder_take_value_separator(d)) return -1;
        if (!bz_jder_expect_char(d, '[')) return -1;
        // fix #8129: the array is open; fix #9508: MaxDepth guard.
        if (!bz_jder_enter_container(d)) return -1;
        bz_jder_ctr_push(d, BZ_JDER_CTR_ARRAY);  // fix #9959
        return -1;  // count unknown
    }
    uint32_t cnt = 0;
    // fix #9944 / stdlib §2.15 (v0.361): the array's kind tag precedes the
    // element count.  A truncated header returns -1 without raising, as the
    // count read below always has (the count is the array's first read).
    uint8_t tag = 0;
    if (!bz_binder_read_byte_impl(d, &tag)) return -1;
    if (tag != BZ_BIN_ARRAY) {
        bz_ser_throw_at_binary("Unexpected binary value kind (§2.15)", d->pos - 1);
        return -1;
    }
    if (!bz_binder_read_le32_impl(d, &cnt)) return -1;
    ++d->bin_depth;  // #2349: the array is open
    return (int32_t)cnt;
}

int8_t bz_binder_has_more_elements(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        // fix #9959 / stdlib §2.14, §2.15 (v0.361): `HasMoreElements()` is the
        // end-of-container probe for the INNERMOST open container — an object
        // OR an array — in every format.  In JSON it answers at the closing
        // '}' of an object exactly as it answers at the closing ']' of an
        // array: inside an object it is true while a member's NAME follows and
        // false at the object's end.
        //
        // It used to peek for ']' only, so inside an object it answered true
        // unconditionally — even for "{}" — and a hand-written object reader
        // (stdlib §2.14's IDeserializer surface: "while d.HasMoreElements()
        // do var name := d.ReadFieldName() ... end") could not be written at
        // all: the loop never ended and the name read at the closing '}'
        // handed the caller a null.
        bz_jder_skip_ws(d);
        if (d->pos >= d->len) return 0;
        const uint8_t c = d->data[d->pos];
        const int kind = bz_jder_ctr_innermost(d);
        if (kind == BZ_JDER_CTR_OBJECT) {
            // The object has ended: its closing '}'.
            if (c == '}') return 0;
            // A ',' directly before the '}' is the object's TRAILING comma:
            // the object has no more members.  The comma itself belongs to the
            // object — EndObject consumes it under JsonOptions.
            // AllowTrailingCommas and reports it otherwise — so it is NOT
            // consumed here; only looked past.
            if (c == ',') {
                const int64_t saved = d->pos;
                ++d->pos;
                bz_jder_skip_ws(d);
                const uint8_t closer = (d->pos < d->len) ? d->data[d->pos] : 0;
                d->pos = saved;
                if (closer == '}') return 0;
            }
            return 1;
        }
        if (kind == BZ_JDER_CTR_ARRAY || kind == 0) {
            // The array has ended: its closing ']'.  (The array's probe is
            // the one this file has always had; nothing here changes it.)
            if (c == ']') return 0;
            return 1;
        }
        // The nesting is deeper than the kind stack holds (MaxDepth = 0,
        // "unlimited"): answer from the shape alone.
        if (c == ']' || c == '}') return 0;
        return 1;
    }
    // Count-prefixed format: caller drives the loop; this is a placeholder.
    return 0;
}

void bz_binder_end_array(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);
    if (d->kind >= 1) {
        bz_jder_skip_ws(d);
        // fix #8129 / stdlib §2.15 JsonOptions.AllowTrailingCommas: a trailing
        // comma immediately before the ']' belongs to THIS array.  When the
        // option tolerates it, the array consumes it HERE: leaving it behind
        // would make the ENCLOSING object report it as its own trailing comma
        // (and, with the '}' now required, as a missing '}' — a misleading
        // diagnostic for a JSON text the option says to accept).
        //
        // When the option does NOT tolerate it, the comma is left where it is
        // (the pre-existing behaviour): the enclosing object's trailing-comma
        // check reports it, and an agent-path EndArray that stops short of
        // the ']' is not turned into a new rejection here.
        if (d->pos < d->len && d->data[d->pos] == ',' && d->allow_trailing_commas) {
            ++d->pos;  // skip the tolerated trailing comma
            bz_jder_skip_ws(d);
        }
        if (d->pos < d->len && d->data[d->pos] == ']') ++d->pos;
        if (d->json_depth > 0) --d->json_depth;   // fix #8129: the array is closed
        bz_jder_ctr_pop(d);  // fix #9959
        bz_binder_root_closed(d, d->json_depth);  // #2349
        return;
    }
    /* no trailer */
    if (d->bin_depth > 0) --d->bin_depth;
    bz_binder_root_closed(d, d->bin_depth);  // #2349
}

// ---------------------------------------------------------------------------
// §9.8 tier-3: identity-tag graph deserialization helpers
//
// Wire format (per §9.8 / tier-3 design):
//   Before each class-typed component in `serialized graph` mode, the wire
//   carries one byte marker:
//     BZ_SER_INLINE (0x01) + LE32 tag_id  → inline object follows; register tag
//     BZ_SER_REF    (0x02) + LE32 tag_id  → back-edge; resolve from table
//
// The tag table (tag_ptrs, tag_in_progress) is embedded in bz_binder_t and
// grows dynamically; tag_id is 1-based (slot index = tag_id - 1).
// ---------------------------------------------------------------------------

// Ensure the tag table has room for at least `tag_id` entries.
static void bz_binder_graph_ensure_slot(bz_binder_t* d, int32_t tag_id) {
    if (tag_id <= d->tag_count) return;
    // Grow both parallel arrays to cover slots 0 .. tag_id-1.
    void** new_ptrs = static_cast<void**>(
        realloc(d->tag_ptrs, (size_t)tag_id * sizeof(void*)));
    int8_t* new_ip = static_cast<int8_t*>(
        realloc(d->tag_in_progress, (size_t)tag_id * sizeof(int8_t)));
    // Zero-initialize the newly added slots.
    for (int32_t i = d->tag_count; i < tag_id; ++i) {
        new_ptrs[i] = nullptr;
        new_ip[i]   = 0;
    }
    d->tag_ptrs        = new_ptrs;
    d->tag_in_progress = new_ip;
    d->tag_count       = tag_id;
}

// Read the graph marker byte + tag_id from the wire.
// Returns:
//   BZ_SER_INLINE (1) → inline object; *out_tag set to the tag_id
//   BZ_SER_REF    (2) → back-edge ref; *out_tag set to the tag_id
//   0             → truncated / unexpected input
//
// §2.15 v0.139 JSON form:
//   INLINE: the next JSON value is an object whose first field is `"$id":n`.
//     We consume `{` + `"$id":n` and optionally the trailing `,`.  Set
//     json_obj_preread=1 so bz_binder_begin_object skips re-reading `{`.
//     Returns BZ_SER_INLINE; *out_tag = n.
//   REF: the next JSON value is `{"$ref":n}`.
//     We consume the entire object.  Returns BZ_SER_REF; *out_tag = n.
//   Malformed / missing: returns 0, *out_tag = 0.
int32_t bz_binder_read_graph_marker(void* derp, int32_t* out_tag) {
    auto* d = static_cast<bz_binder_t*>(derp);
    *out_tag = 0;

    if (d->kind >= 1) {
        // JSON path — per §2.15 v0.139.
        bz_jder_skip_ws(d);
        if (d->pos >= d->len || d->data[d->pos] != '{') {
            bz_ser_throw_at_json("Expected '{' for JSON graph-identity token (§2.15 v0.139)",
                                 d);
            return 0;
        }
        ++d->pos;  // consume '{'

        // Parse the first field name (must be "$id" or "$ref").
        bz_jder_skip_ws(d);
        if (d->pos >= d->len || d->data[d->pos] != '"') {
            bz_ser_throw_at_json("Expected '\"' in JSON graph-identity object (§2.15 v0.139)",
                                 d);
            return 0;
        }
        // Read the key without allocating: find the closing '"'.
        ++d->pos;  // skip opening '"'
        // Collect key bytes up to the closing '"' (no escape handling needed for
        // the reserved "$id"/"$ref" keys which contain only ASCII).
        const int64_t keyStart = d->pos;
        while (d->pos < d->len && d->data[d->pos] != '"') ++d->pos;
        const int64_t keyLen = d->pos - keyStart;
        if (d->pos < d->len) ++d->pos;  // skip closing '"'

        // Determine which token this is.
        bool isId  = (keyLen == 3 &&
                      d->data[keyStart+0] == '$' &&
                      d->data[keyStart+1] == 'i' &&
                      d->data[keyStart+2] == 'd');
        bool isRef = (keyLen == 4 &&
                      d->data[keyStart+0] == '$' &&
                      d->data[keyStart+1] == 'r' &&
                      d->data[keyStart+2] == 'e' &&
                      d->data[keyStart+3] == 'f');

        if (!isId && !isRef) {
            bz_ser_throw_at_json("Expected \"$id\" or \"$ref\" as first field in JSON "
                                 "graph-identity object (§2.15 v0.139)", d);
            return 0;
        }

        // Skip ':' between key and value.
        if (!bz_jder_expect_char(d, ':')) return 0;

        // Parse the integer tag_id.
        int64_t tag_id = bz_jder_parse_int(d);
        *out_tag = (int32_t)tag_id;

        if (isRef) {
            // Ref: consume the closing '}' (the entire {"$ref":n} object).
            bz_jder_skip_ws(d);
            if (d->pos < d->len && d->data[d->pos] == '}') ++d->pos;
            return BZ_SER_REF;
        }

        // Inline ("$id"):  the object continues with real fields.
        // Consume optional ',' after the "$id":n entry.
        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == ',') ++d->pos;
        // Mark that begin_object must skip reading '{' (already consumed).
        d->json_obj_preread = 1;
        return BZ_SER_INLINE;
    }

    // Binary path (original implementation).
    uint8_t marker = 0;
    if (!bz_binder_read_byte_impl(d, &marker)) { *out_tag = 0; return 0; }
    uint32_t tag_id = 0;
    if (!bz_binder_read_le32_impl(d, &tag_id)) { *out_tag = 0; return 0; }
    *out_tag = (int32_t)tag_id;
    return (int32_t)marker;
}

// Mark tag_id as "currently being constructed" (cycle-detection sentinel).
// Called just before beginning to construct the object for this tag.
void bz_binder_graph_mark_in_progress(void* derp, int32_t tag_id) {
    if (!derp || tag_id <= 0) return;
    auto* d = static_cast<bz_binder_t*>(derp);
    bz_binder_graph_ensure_slot(d, tag_id);
    d->tag_in_progress[tag_id - 1] = 1;
    d->tag_ptrs[tag_id - 1]        = nullptr;
}

// Register the constructed object pointer for tag_id (construction complete).
// Clears the in-progress flag.
void bz_binder_graph_register_tag(void* derp, int32_t tag_id, void* ptr) {
    if (!derp || tag_id <= 0) return;
    auto* d = static_cast<bz_binder_t*>(derp);
    bz_binder_graph_ensure_slot(d, tag_id);
    d->tag_ptrs[tag_id - 1]        = ptr;
    d->tag_in_progress[tag_id - 1] = 0;
}

// Resolve a tag_id to its object pointer.
// Returns NULL if:
//   - tag_id out of range (not yet registered) → indicates a cycle or bad input
//   - tag_in_progress[tag_id-1] = 1 → cycle: object still being constructed
// Per §9.8: a cycle raises SerializationException; the codegen checks for NULL
// and throws.
void* bz_binder_graph_resolve_tag(void* derp, int32_t tag_id) {
    if (!derp || tag_id <= 0) return nullptr;
    auto* d = static_cast<bz_binder_t*>(derp);
    if (tag_id > d->tag_count)     return nullptr;  // not yet registered
    if (d->tag_in_progress[tag_id - 1]) return nullptr;  // cycle
    return d->tag_ptrs[tag_id - 1];
}

// §9.8 tier-4: polymorphic-dispatch deserialization entry point.
//
// Reads the opening object and the "$type" discriminator field, then sets up
// state so the concrete type's synthesized Deserialize (which calls
// bz_binder_begin_object) reads the REMAINING fields without re-consuming
// the object header.
//
// Binary: reads LE32(field_count), reads field-name ("$type"), reads discriminator
//         string.  Sets poly_preread_count = field_count - 1 so the concrete's
//         bz_binder_begin_object returns field_count - 1.
//
// JSON:   reads '{', pre-counts fields (N), reads "$type":value, sets
//         poly_preread_count = N - 1 so the concrete's bz_binder_begin_object
//         returns N - 1 without re-reading '{' (json_obj_preread is NOT set since
//         poly_preread_count is the primary gate).
//
// Returns: a newly-allocated bz_string* (rc=1) holding the discriminator value.
//          The caller must bz_string_release it.  Returns nullptr and throws
//          SerializationException if the first field is not "$type" or input
//          is truncated.
//
// After this call, invoke the concrete type's synthesized Deserialize(d) as
// usual; its bz_binder_begin_object will consume poly_preread_count and return
// the pre-set value (without reading another object header from the stream).
// The concrete's bz_binder_end_object closes the same outer object.
void* bz_binder_read_poly_discriminator(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);

    if (d->kind >= 1) {
        // JSON path.
        // §9.8 / §2.15 v0.139: when the graph-identity marker reader already consumed
        // '{' and "$id":n (setting json_obj_preread=1), we must NOT read '{' again.
        // Clear the preread flag and continue reading the next field ("$type").
        bool preread = (d->json_obj_preread != 0);
        if (preread) {
            d->json_obj_preread = 0;  // consumed
            d->in_object = true;
        } else {
            bz_jder_skip_ws(d);
            if (d->pos >= d->len || d->data[d->pos] != '{') {
                bz_ser_throw_read(d, "Polymorphic deserialize: expected '{' (§9.8)", nullptr);
                return nullptr;
            }
            ++d->pos;  // consume '{'
            d->in_object = true;
        }

        // Pre-count the remaining fields (from current position).
        int32_t total_count = bz_jder_count_object_fields(d);
        // fix #2432 (§9.8 / stdlib §2.15, v0.235): mirrors #2427's fix on the
        // "$case" sibling below (bz_binder_read_case_discriminator) — LSan-
        // confirmed via a truncated {"$type":"leaf","V":9 (missing '}'): the
        // pre-count itself raises internally (and returns -1) on truncation, an
        // already-in-flight exception the unconditional bz_ser_throw a few lines
        // down would otherwise supersede/orphan. Bail out before re-inspecting.
        if (bz_exc) return nullptr;
        if (total_count <= 0) {
            bz_ser_throw_read(d, "Polymorphic deserialize: empty object, missing \"$type\" field (§9.8)",
                         nullptr);
            return nullptr;
        }

        // Read the first field name — must be "$type".
        bz_jder_skip_ws(d);
        // Skip optional comma before the first field in preread mode (there should
        // not be one at the first field, but handle defensively).
        if (d->pos < d->len && d->data[d->pos] == ',') ++d->pos;
        bz_jder_skip_ws(d);
        // Check for '}' (empty object).
        if (d->pos >= d->len || d->data[d->pos] == '}') {
            bz_ser_throw_read(d, "Polymorphic deserialize: missing \"$type\" field (§9.8)", nullptr);
            return nullptr;
        }
        // Parse the key (without allocating: just verify it's "$type").
        if (d->data[d->pos] != '"') {
            bz_ser_throw_read(d, "Polymorphic deserialize: expected '\"' for field name (§9.8)", nullptr);
            return nullptr;
        }
        ++d->pos;  // skip opening '"'
        const int64_t kStart = d->pos;
        while (d->pos < d->len && d->data[d->pos] != '"') ++d->pos;
        const int64_t kLen = d->pos - kStart;
        if (d->pos < d->len) ++d->pos;  // skip closing '"'
        // Verify key is "$type".
        bool isTypeKey = (kLen == 5 &&
                          d->data[kStart+0] == '$' &&
                          d->data[kStart+1] == 't' &&
                          d->data[kStart+2] == 'y' &&
                          d->data[kStart+3] == 'p' &&
                          d->data[kStart+4] == 'e');
        if (!isTypeKey) {
            bz_ser_throw_read(d, "Polymorphic deserialize: first field must be \"$type\" (§9.8)", nullptr);
            return nullptr;
        }
        // Skip ':'.
        if (!bz_jder_expect_char(d, ':')) {
            // fix #2432 (§9.8 / stdlib §2.15, v0.235): bz_jder_expect_char already
            // raised internally (bz_ser_throw_at_json) on failure; bail out before
            // the manual bz_ser_throw below supersedes it (Bug-A pattern). By
            // inspection, byte-identical in shape to the LSan-confirmed "$case"
            // sibling a few lines down (bz_binder_read_case_discriminator).
            if (bz_exc) return nullptr;
            bz_ser_throw_read(d, "Polymorphic deserialize: expected ':' after \"$type\" (§9.8)", nullptr);
            return nullptr;
        }
        // fix #2419 (§9.8 / stdlib §2.15, v0.235): skip whitespace between the
        // "$type" colon and its value — the identical gap flagged (but not
        // independently confirmed) on this function's "$case" sibling
        // (bz_binder_read_case_discriminator, above); see the fix comment
        // there for the full rationale.
        bz_jder_skip_ws(d);
        // Read the discriminator string value.
        void* disc = bz_jder_parse_string(d);
        if (!disc) {
            // fix #2432 (§9.8 / stdlib §2.15, v0.235): bz_jder_parse_string raises
            // internally on every malformed-input path; the one exception (OOM in
            // bz_jder_cps_to_bz_string) returns nullptr WITHOUT throwing, so the
            // manual bz_ser_throw below remains the correct safety net for THAT
            // case. Bail out only when an exception is already in flight. By
            // inspection, byte-identical in shape to the LSan-confirmed "$case"
            // sibling a few lines down (bz_binder_read_case_discriminator).
            if (bz_exc) return nullptr;
            bz_ser_throw_read(d, "Polymorphic deserialize: failed to read \"$type\" value (§9.8)", nullptr);
            return nullptr;
        }
        // Skip optional ',' after "$type" value.
        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == ',') ++d->pos;

        // Set preread_count so concrete's begin_object returns total_count-1.
        d->poly_preread_count = total_count - 1;
        d->poly_preread_active = 1;  // honour a zero remaining-field count (#2046)
        // Note: do NOT set json_obj_preread here — poly_preread_count gates the
        // begin_object path directly without going through the JSON preread path.
        return disc;
    }

    // Binary path.
    uint32_t field_count = 0;
    // fix #9944 / stdlib §2.15 (v0.361): the object's kind tag precedes the
    // field count.
    if (!bz_binder_expect_tag(d, BZ_BIN_OBJECT,
                              "Polymorphic deserialize: truncated binary object header (§9.8)"))
        return nullptr;
    if (!bz_binder_read_le32_impl(d, &field_count)) {
        bz_ser_throw_read(d, "Polymorphic deserialize: truncated binary object header (§9.8)", nullptr);
        return nullptr;
    }
    if (field_count == 0) {
        bz_ser_throw_read(d, "Polymorphic deserialize: empty object, missing \"$type\" field (§9.8)", nullptr);
        return nullptr;
    }
    // Read field name (should be "$type").
    void* keyStr = bz_binder_read_bz_string(d);
    // fix #8585: a truncated name has already raised (bz_binder_read_bz_string,
    // #2403); a second raise would overwrite the pending-exception slot and
    // orphan (leak) the first -- the #2427 / #2432 shape on the binary path.
    if (!keyStr && bz_exc) return nullptr;
    if (!keyStr) {
        bz_ser_throw_read(d, "Polymorphic deserialize: missing field name (§9.8)", nullptr);
        return nullptr;
    }
    // Verify key is "$type" (length 5, ASCII).
    const auto* kbz = static_cast<const bz_string_struct*>(keyStr);
    bool isTypeKey = (kbz->len == 5 && kbz->width == 1);
    if (isTypeKey) {
        const uint8_t* kd = static_cast<const uint8_t*>(kbz->data);
        isTypeKey = (kd[0]=='$' && kd[1]=='t' && kd[2]=='y' && kd[3]=='p' && kd[4]=='e');
    }
    bz_string_release(keyStr);
    if (!isTypeKey) {
        bz_ser_throw_read(d, "Polymorphic deserialize: first binary field must be \"$type\" (§9.8)", nullptr);
        return nullptr;
    }
    // fix #9568 (stdlib §2.15): the field's value-length prefix.
    if (!bz_binder_read_field_value_len(d, d->pos)) return nullptr;
    d->bin_value_pending = 0;
    // Read discriminator string value.
    void* disc = bz_binder_read_bz_string(d);
    if (!disc && bz_exc) return nullptr;  // fix #8585: already raised
    if (!disc) {
        bz_ser_throw_read(d, "Polymorphic deserialize: failed to read \"$type\" binary value (§9.8)", nullptr);
        return nullptr;
    }
    // Set preread_count so concrete's begin_object returns field_count-1.
    d->poly_preread_count = (int32_t)(field_count - 1);
    d->poly_preread_active = 1;  // honour a zero remaining-field count (#2046)
    d->in_object = true;
    return disc;
}

// §9.8 choice serialization (v0.200): read the leading "$case" discriminator of a
// choice's serialized object form and set up poly_preread_count so the following
// bz_binder_begin_object returns the remaining (payload) field count without
// re-reading the object header.  Structurally identical to
// bz_binder_read_poly_discriminator, but the reserved key it requires is "$case"
// (stdlib §2.15's $-reserved set) instead of "$type".
//
// Per §9.8: the discriminator is read FIRST, consumed by case dispatch before
// any payload binding; an object that does not lead with "$case" (or is empty)
// raises SerializationException.  The returned bz_string* (rc=1) holds the case
// discriminator value (the case's declared name or its `serialized "<name>"`
// rename); the caller dispatches on it and must bz_string_release it.
void* bz_binder_read_case_discriminator(void* derp) {
    auto* d = static_cast<bz_binder_t*>(derp);

    if (d->kind >= 1) {
        // JSON path.  (A value-like choice is a value type — it never carries a
        // "$id" identity tag — so the graph-marker preread does not apply here;
        // we still honour json_obj_preread defensively, mirroring the poly path.)
        bool preread = (d->json_obj_preread != 0);
        if (preread) {
            d->json_obj_preread = 0;  // consumed
            d->in_object = true;
        } else {
            // fix #9048 (§9.8 / stdlib §2.15, v0.359): the choice's object is a
            // VALUE, so the ',' that separates it from the value before it — an
            // array element after the first, a member value — is taken HERE,
            // exactly as the record/class sibling bz_binder_begin_object does
            // (see its fix #8129 note).  Without it the reader stopped after the
            // FIRST element of an array of choices: the cursor still sat on the
            // ',' and the '{' check below rejected the next element with
            // "Choice deserialize: expected '{' (§9.8)" — while the SAME shape
            // read as a record or an enum (whose readers take the separator)
            // deserialized every element.
            if (!bz_jder_take_value_separator(d)) return nullptr;
            bz_jder_skip_ws(d);
            if (d->pos >= d->len || d->data[d->pos] != '{') {
                bz_ser_throw_read(d, "Choice deserialize: expected '{' (§9.8)", nullptr);
                return nullptr;
            }
            ++d->pos;  // consume '{'
            d->in_object = true;
        }

        int32_t total_count = bz_jder_count_object_fields(d);
        // fix #2427 (§9.8 / stdlib §2.15, v0.235): bz_jder_count_object_fields
        // itself raises SerializationException (and returns -1) when the object
        // is truncated before its closing '}' — an already-in-flight exception.
        // total_count == -1 also satisfies `total_count <= 0` below, so without
        // this check the unconditional bz_ser_throw a few lines down would
        // SUPERSEDE that exception with a second, unrelated one ("missing
        // \"$case\"") — orphaning/leaking the first exception object (its own
        // heap-allocated message string included). Bail out immediately instead,
        // mirroring the pending-check idiom used throughout this file (e.g.
        // bezel_runtime_decimal_guid.cpp's `if (bz_exc) return 0;`) and the
        // RECORD-side sibling (bz_binder_begin_object's JSON path), which does
        // not double-throw because it propagates total_count/-1 straight to its
        // codegen caller's own emitPendingCheck() rather than re-inspecting it.
        if (bz_exc) return nullptr;
        if (total_count <= 0) {
            bz_ser_throw_read(d, "Choice deserialize: empty object, missing \"$case\" "
                         "discriminator (§9.8)", nullptr);
            return nullptr;
        }

        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == ',') ++d->pos;
        bz_jder_skip_ws(d);
        if (d->pos >= d->len || d->data[d->pos] == '}') {
            bz_ser_throw_read(d, "Choice deserialize: missing \"$case\" discriminator (§9.8)",
                         nullptr);
            return nullptr;
        }
        if (d->data[d->pos] != '"') {
            bz_ser_throw_read(d, "Choice deserialize: expected '\"' for field name (§9.8)",
                         nullptr);
            return nullptr;
        }
        ++d->pos;  // skip opening '"'
        const int64_t kStart = d->pos;
        while (d->pos < d->len && d->data[d->pos] != '"') ++d->pos;
        const int64_t kLen = d->pos - kStart;
        if (d->pos < d->len) ++d->pos;  // skip closing '"'
        bool isCaseKey = (kLen == 5 &&
                          d->data[kStart+0] == '$' &&
                          d->data[kStart+1] == 'c' &&
                          d->data[kStart+2] == 'a' &&
                          d->data[kStart+3] == 's' &&
                          d->data[kStart+4] == 'e');
        if (!isCaseKey) {
            // §9.8: dispatch must select the case before component binding can
            // begin — an object that does not lead with the discriminator faults.
            bz_ser_throw_read(d, "Choice deserialize: object does not lead with the "
                         "\"$case\" discriminator (§9.8)", nullptr);
            return nullptr;
        }
        if (!bz_jder_expect_char(d, ':')) {
            // fix #2432 (§9.8 / stdlib §2.15, v0.235): bz_jder_expect_char already
            // raised internally (bz_ser_throw_at_json) on failure; bail out before
            // the manual bz_ser_throw below supersedes it (Bug-A pattern,
            // LSan-confirmed: a non-colon byte after "$case" leaked 123 bytes /
            // 3 allocations behind the wrong exception message).
            if (bz_exc) return nullptr;
            bz_ser_throw_read(d, "Choice deserialize: expected ':' after \"$case\" (§9.8)",
                         nullptr);
            return nullptr;
        }
        // fix #2419 (§9.8 / stdlib §2.15, v0.235): skip whitespace between the
        // "$case" colon and its value so ordinary/pretty-printed JSON spacing
        // (`"$case": "Both"`) is tolerated exactly like every other field-value
        // read in this file (e.g. bz_binder_read_string at line ~1560, which
        // skips ws before its own bz_jder_parse_string call). Without this,
        // bz_jder_parse_string_cps requires d->pos to sit exactly on the
        // opening '"' and spuriously raises "failed to read \"$case\" value"
        // on legally-formatted, RFC 8259-compliant JSON.
        bz_jder_skip_ws(d);
        void* disc = bz_jder_parse_string(d);
        if (!disc) {
            // fix #2432 (§9.8 / stdlib §2.15, v0.235): bz_jder_parse_string raises
            // internally on every malformed-input path; the one exception (OOM in
            // bz_jder_cps_to_bz_string) returns nullptr WITHOUT throwing, so the
            // manual bz_ser_throw below remains the correct safety net for THAT
            // case. Bail out only when an exception is already in flight
            // (Bug-A pattern, LSan-confirmed: an unknown \z escape in the "$case"
            // value leaked 122 bytes / 3 allocations behind the wrong message).
            if (bz_exc) return nullptr;
            bz_ser_throw_read(d, "Choice deserialize: failed to read \"$case\" value (§9.8)",
                         nullptr);
            return nullptr;
        }
        bz_jder_skip_ws(d);
        if (d->pos < d->len && d->data[d->pos] == ',') ++d->pos;

        d->poly_preread_count = total_count - 1;
        d->poly_preread_active = 1;  // honour a zero remaining-field count (#2046)
        return disc;
    }

    // Binary path.
    uint32_t field_count = 0;
    // fix #9944 / stdlib §2.15 (v0.361): the object's kind tag precedes the
    // field count.
    if (!bz_binder_expect_tag(d, BZ_BIN_OBJECT,
                              "Choice deserialize: truncated binary object header (§9.8)"))
        return nullptr;
    if (!bz_binder_read_le32_impl(d, &field_count)) {
        bz_ser_throw_read(d, "Choice deserialize: truncated binary object header (§9.8)",
                     nullptr);
        return nullptr;
    }
    if (field_count == 0) {
        bz_ser_throw_read(d, "Choice deserialize: empty object, missing \"$case\" "
                     "discriminator (§9.8)", nullptr);
        return nullptr;
    }
    void* keyStr = bz_binder_read_bz_string(d);
    if (!keyStr && bz_exc) return nullptr;  // fix #8585: already raised
    if (!keyStr) {
        bz_ser_throw_read(d, "Choice deserialize: missing field name (§9.8)", nullptr);
        return nullptr;
    }
    const auto* kbz = static_cast<const bz_string_struct*>(keyStr);
    bool isCaseKey = (kbz->len == 5 && kbz->width == 1);
    if (isCaseKey) {
        const uint8_t* kd = static_cast<const uint8_t*>(kbz->data);
        isCaseKey = (kd[0]=='$' && kd[1]=='c' && kd[2]=='a' && kd[3]=='s' && kd[4]=='e');
    }
    bz_string_release(keyStr);
    if (!isCaseKey) {
        bz_ser_throw_read(d, "Choice deserialize: object does not lead with the \"$case\" "
                     "discriminator (§9.8)", nullptr);
        return nullptr;
    }
    // fix #9568 (stdlib §2.15): the field's value-length prefix.
    if (!bz_binder_read_field_value_len(d, d->pos)) return nullptr;
    d->bin_value_pending = 0;
    void* disc = bz_binder_read_bz_string(d);
    if (!disc && bz_exc) return nullptr;  // fix #8585: already raised
    if (!disc) {
        bz_ser_throw_read(d, "Choice deserialize: failed to read \"$case\" binary value (§9.8)",
                     nullptr);
        return nullptr;
    }
    d->poly_preread_count = (int32_t)(field_count - 1);
    d->poly_preread_active = 1;  // honour a zero remaining-field count (#2046)
    d->in_object = true;
    return disc;
}

// §2.15 / §9.8: the SerializationException vtable pointer registered by the
// codegen-generated main prologue (bz_ser_exc_vtable_init).  Initially null;
// set before any user code can throw.  bz_ser_throw uses this so runtime-
// internal throws produce a well-formed exception with a valid vtable, enabling
// emitIsA's catch dispatch to work correctly (it dereferences vtable[0]).
void* bz_ser_exc_vtable = nullptr;

void bz_ser_exc_vtable_init(void* vtable) {
    bz_ser_exc_vtable = vtable;
}

// bz_ser_throw: build a minimal SerializationException-like exception object
// and store it in the global bz_exc slot.  Uses bz_ser_exc_vtable (registered
// by the main prologue) so that the exception passes emitIsA's type check.
// The legacy `ser_exn_vtable` parameter is kept for ABI compatibility but
// ignored — the global is always used so runtime-internal JSON throws work.
void bz_ser_throw(const char* msg, void* /*ser_exn_vtable*/) {
    // §2.15 / #1033: build a SerializationException object (§31.4 layout) with a
    // PROPERLY REFCOUNTED message. The built-in exception disposer (bz$exDisposeMsg,
    // vtable slot 2) releases the owned Message@8 via bz_string_release on disposal
    // (#1033 / §31.1 / §28.9), so the message MUST be a normal refcounted bz_string
    // (rc = 1, independently-allocated data + header) — exactly like bz_scope_make_ioe
    // and lowerNew's +1 producer — NOT an rc=0 string packed into the same block.
    //
    // The earlier single-contiguous-block design (rc=0 embedded at offset 16) was
    // crafted for the former NO-OP disposer, where free(exc_obj) reclaimed the whole
    // block at once. Under the string-releasing disposer that embedded layout
    // CORRUPTS THE HEAP: bz_string_release sees rc=0 (not the sentinel), decrements
    // it to -1, and free()s the data pointer AND the header — both interior pointers
    // into the same block — then emitDisposeAndReclaim free()s the block. That
    // double-free crashed every deserialization "raises" path (malformed JSON, type
    // mismatch, unknown field, NaN/Infinity, depth limit, …). The exception object is
    // now calloc'd (BZ_EXC_OBJ_SIZE, message slot null); the disposer frees the
    // message, then free(obj) reclaims the exception block — balanced, no leak.
    void* obj = calloc(1, (size_t)BZ_EXC_OBJ_SIZE);
    memcpy(obj, &bz_ser_exc_vtable, sizeof(void*));  // slot 0 = vtable
    if (msg) {
        void* s = bz_make_string(msg, (int64_t)strlen(msg));  // rc = 1 (+1 transfer)
        memcpy((uint8_t*)obj + 8, &s, sizeof(void*));         // slot 1 = Message@8
    }

    extern thread_local void* bz_exc;
    bz_exc = obj;
}

// OwningBuffer<byte> helpers --------------------------------------------------

// Allocate an OwningBuffer<byte> containing a copy of `data[0..len)`.
// Returns bz_array_t* (elem_size 1).  Caller owns the result.
void* bz_owned_buffer_byte_alloc(const uint8_t* data, int64_t len) {
    void* arr = bz_array_alloc(1, len > 0 ? len : 1);
    if (data && len > 0) {
        auto* a = static_cast<bz_array_t*>(arr);
        memcpy(a->data, data, (size_t)len);
        a->count = len;
    }
    return arr;
}

// Return a pointer+length pair from an OwningBuffer<byte> (bz_array_t* with
// elem_size 1).  The span borrows from the buffer; the buffer must outlive it.
void bz_owned_buffer_get_span(void* bufp,
                               const uint8_t** data_out,
                               int64_t* len_out) {
    if (!bufp) { *data_out = nullptr; *len_out = 0; return; }
    auto* arr = static_cast<bz_array_t*>(bufp);
    *data_out = static_cast<const uint8_t*>(arr->data);
    *len_out  = arr->count;
}

} // extern "C" (binary serialization)
