#pragma once

// The `with`-SOURCE family (§9.5) — the DECLARED kind of a `with` source.
//
// §9.5 (v0.360), verbatim: "The source expression must be **record-typed**;
// `with` produces a copy with the named fields replaced — the original record
// value is unchanged. A `with` expression whose source is class-typed is a
// **compile error naming this rule** ... The discriminator is the source
// expression's **type kind**, never the presence of `new`."
//
// WHY THIS TABLE EXISTS.  The `with` machinery reads the source's kind from
// the COMPILER's own representation — the user `ast::TypeDecl` behind a
// `TypeRef` (`TypeRef::declaration->kind`).  That answers only for a
// USER-declared type.  The compiler models the built-in types WITHOUT a user
// TypeDecl: each resolves to a declaration-less Named TypeRef, or to a
// SYNTHETIC `TypeSymbol` whose `kind` bit the compiler hard-wires.  So a
// built-in source's kind is never read from its DECLARATION — and the
// built-in RECORDS (the spec / stdlib declare them `public record`) are
// therefore invisible to the §9.5 machinery.
//
// So the kind is decided HERE, from the spec / stdlib DECLARATION, and the
// compiler's representation never decides it.
//
// MAINTENANCE.  A built-in type is classified by exactly ONE of the tables
// below — the RECORDS (§9.5 admits a record-typed source) and the CLASSES
// (§9.5 rejects a class-typed source).  A built-in type in NEITHER table is
// one this compiler does not model as a `with` source at all; adding one to
// the spec means adding it here.

#include <array>
#include <span>
#include <string_view>

#include "common/BuiltinRegistry.hpp"  // isBuiltinExceptionName
#include "sema/SpanFamily.hpp"          // isIntrinsicSpanRecord — §3.3 / §4.14 / §4.15
#include "sema/Symbol.hpp"              // TypeSymbol
#include "sema/TypeRef.hpp"             // TypeRef

namespace bezel::sema {

// The built-in names the spec / stdlib declare as `public record`.  Each name
// below carries its declaration:
//
//   stdlib §4.8   `public record DictionaryEntry<K, V>(Key: K, Value: V);`
//   spec  §31.4   `public record ExceptionInfo(TypeName: string, Message: string, StackTrace: string);`
//   stdlib §2.15  `public record JsonOptions(Indented: bool, IndentWidth: int, AllowTrailingCommas: bool, IgnoreUnknownFields: bool, MaxDepth: int);`
//   spec  §16.3   `public record Range<T>: IEnumerable<T>`   (stdlib §9.8)
//   stdlib §3.3   `public record ReadOnlyStringSpan(Source: string, Start: int, Length: int);`
//   stdlib §4.14  `public record Span<T>(Buffer: OwningBuffer<T>, Start: int, Length: int);` (+ ReadOnlySpan)
//   stdlib §4.15  `public record ArraySpan<T>(Source: Array<T>, Start: int, Length: int);` (+ ReadOnlyArraySpan)
//   stdlib §2.5   `public record DateTime` / `TimeSpan` / `DateOnly` / `TimeOnly`
//   stdlib §2.6   `public record Guid`
//   stdlib §6.1   `public record CancellationToken`
//   stdlib §10.0  `public record IntPtr` / `UIntPtr`
//   stdlib §10.5  `public record Ptr<T>`
//
// §9.5 admits a record-typed source, so EVERY name here is a source the `with`
// copy applies to — whether or not this compiler mints that copy yet.
inline bool isBuiltinRecordName(std::string_view n) {
    return n == "DictionaryEntry" ||  // stdlib §4.8
           n == "ExceptionInfo" ||     // spec §31.4
           n == "JsonOptions" ||       // stdlib §2.15
           n == "Range" ||             // spec §16.3 / stdlib §9.8
           n == "Span" ||              // stdlib §4.14
           n == "ReadOnlySpan" ||      // stdlib §4.14
           n == "ArraySpan" ||         // stdlib §4.15
           n == "ReadOnlyArraySpan" || // stdlib §4.15
           n == "ReadOnlyStringSpan" ||// stdlib §3.3
           n == "DateTime" ||          // stdlib §2.5
           n == "TimeSpan" ||          // stdlib §2.5
           n == "DateOnly" ||          // stdlib §2.5
           n == "TimeOnly" ||          // stdlib §2.5
           n == "Guid" ||              // stdlib §2.6
           n == "CancellationToken" || // stdlib §6.1
           n == "Ptr" ||               // stdlib §10.5
           n == "IntPtr" ||            // stdlib §10.0
           n == "UIntPtr";             // stdlib §10.0
}

// Is `rt` a BUILT-IN record — a record the spec / stdlib declares and the
// compiler models WITHOUT a user TypeDecl (a declaration-less Named TypeRef, or
// the synthetic `TypeSymbol`)?  A USER's own `record Range(...)` is a
// DIFFERENT record: it carries a TypeDecl (or, when imported, a declaring
// module), so it keeps the ordinary record path.
inline bool isBuiltinRecordTypeRef(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    if (const TypeSymbol* ts = rt->declaration) {
        // A compiler-SYNTHETIC built-in symbol: no AST, no declaring module.
        if (ts->decl || !ts->moduleName.empty()) return false;
        return isBuiltinRecordName(ts->name);
    }
    return isBuiltinRecordName(rt->headName());
}

// The built-in record's NAME — the synthetic symbol's name, or the head name
// of a declaration-less Named TypeRef.
inline std::string_view builtinRecordName(const TypeRef* rt) {
    if (!rt) return {};
    if (const TypeSymbol* ts = rt->declaration)
        if (!ts->decl && ts->moduleName.empty()) return ts->name;
    return rt->headName();
}

// The built-in names the spec / stdlib declare as a CLASS (or an interface) —
// the sources §9.5's class-source rejection covers.
//
// The heap-pointer built-ins (the collections, the task family, the sync
// primitives, the serializer handles, ...) are `public class` in the stdlib,
// and the collection / task / event / serializer faces beside them are
// `public interface` — §9.5 rejects BOTH, since it requires a RECORD-typed
// source.
//
// The built-in EXCEPTION types are `public class` (spec §31.4).
inline bool isBuiltinClassName(std::string_view n) {
    if (isBuiltinRecordName(n)) return false;
    // stdlib §7.4 — `public abstract class TextWriter`.
    if (n == "TextWriter") return true;
    // stdlib §4.9 — `public class DrainedEntry<K, V>: IDisposable where V: class`.
    if (n == "DrainedEntry") return true;
    // stdlib §10.1 — `public class CString`.
    if (n == "CString") return true;
    // stdlib §10.2 — `public class WString`.
    if (n == "WString") return true;
    // stdlib §10.3 — `public class RawBytes`.
    if (n == "RawBytes") return true;
    // stdlib §2.13 — `public sealed class Type`.
    if (n == "Type") return true;
    // stdlib §3.2 — `public abstract class Encoding`.
    if (n == "Encoding") return true;
    // spec §31.4 — the built-in EXCEPTION types are classes.
    if (common::isBuiltinExceptionName(n)) return true;
    // The heap-pointer built-ins: the collections, the task family, the sync
    // primitives, the serializer handles — `public class` in the stdlib, or
    // the `public interface` faces beside them.
    return common::isReservedBuiltinTypeName(n) &&
           common::isHeapPointerReferenceBuiltin(n);
}

// The DECLARED kind of a `with` source (§9.5).
//
// §3.1's taxonomy is the authority for WHICH kinds §9.5 admits: §9.5 admits
// the RECORD kinds only ("The source expression must be **record-typed**"),
// so every OTHER kind §3.1 lists — a primitive value type, `string`, an
// enum, a choice, a class, an interface, an array, a function type, the unit
// type — is a compile error naming §9.5.
enum class WithSourceKind {
    Record,     // a record → the §9.5 copy is admitted
    Class,      // a class → a compile error naming §9.5
    Interface,  // an interface → a compile error naming §9.5
    Enum,       // an enum → a compile error naming §10.5
    Choice,     // a choice (§35) → a compile error naming §9.5 / §35.10
    Primitive,  // a primitive value type (§3.1) → a compile error naming §9.5
    String,     // the `string` reference type (§3.1 / §4.6) → §9.5
    Array,      // an inline array (§15) → a compile error naming §9.5
    Function,   // a function type (§27) → a compile error naming §9.5
    Unit,       // the unit type `()` (§3.1) → a compile error naming §9.5
    Unknown,    // not classifiable (a type parameter, an unresolved type)
};

// The DECLARED kind of `rt`, per the spec / stdlib — never per the compiler's
// representation of it.
inline WithSourceKind withSourceKind(const TypeRef* rt) {
    if (!rt) return WithSourceKind::Unknown;
    // A source that is NOT a Named type reference carries NO user TypeDecl,
    // so the declaration-based table below cannot see it: the compiler models
    // a PRIMITIVE (and `string`, which is a Primitive TypeRef with
    // `PrimitiveType::String`), an inline array, a function type and the unit
    // type without any declaration at all.  §3.1's taxonomy decides those
    // kinds here (fix #9466: a primitive / `string` source was admitted, and
    // its init-assignment silently dropped).
    switch (rt->kind) {
        case TypeRef::Kind::Primitive:
            // §8.1 — `Object` is the root CLASS ("public class Object"), not
            // a primitive: §9.5's class-source rejection covers it.
            if (rt->primitive == PrimitiveType::Object)
                return WithSourceKind::Class;
            // §3.1 — "`string` — a reference type with content equality and
            // runtime-managed lifetime" (§4.6): neither a record nor a class.
            if (rt->primitive == PrimitiveType::String)
                return WithSourceKind::String;
            // An unresolved primitive: no verdict.
            if (rt->primitive == PrimitiveType::None)
                return WithSourceKind::Unknown;
            // §3.1 — "Primitive value types — `bool`, the integer types,
            // `float`, `double`, `decimal`, `char`".
            return WithSourceKind::Primitive;
        // §15 — an inline array `[N]T` is a VALUE type of its own kind, with
        // no named fields to replace.
        case TypeRef::Kind::InlineArray: return WithSourceKind::Array;
        // §27 — a function type is a REFERENCE type of its own kind.
        case TypeRef::Kind::Function: return WithSourceKind::Function;
        // §3.1 — "The unit type `()` — exactly one value, also written `()`".
        case TypeRef::Kind::Unit: return WithSourceKind::Unit;
        // A failed resolution: the error is already reported; add no verdict.
        case TypeRef::Kind::Error: return WithSourceKind::Unknown;
        case TypeRef::Kind::Named: break;
    }
    if (const TypeSymbol* ts = rt->declaration) {
        // A compiler-SYNTHETIC built-in symbol (`SemaContext::builtinClassSym`)
        // carries a hard-wired `kind` bit that does NOT always match the
        // declaration: `Range<T>` is a record per spec §16.3, but the symbol
        // says Class (#9447).  So the DECLARATION decides — by NAME.
        if (!ts->decl && ts->moduleName.empty()) {
            if (isBuiltinRecordName(ts->name)) return WithSourceKind::Record;
            if (isBuiltinClassName(ts->name)) return WithSourceKind::Class;
            return WithSourceKind::Unknown;
        }
        switch (ts->kind) {
            case ast::TypeDeclKind::Record: return WithSourceKind::Record;
            case ast::TypeDeclKind::Interface: return WithSourceKind::Interface;
            case ast::TypeDeclKind::Enum: return WithSourceKind::Enum;
            // fix #9482 (§3.1 / §35 / §35.10, v0.360): a CHOICE is a kind of
            // its OWN (§3.1: "Choices — user-defined value types whose values
            // carry one of a fixed set of named cases") — neither a record nor
            // a class — so it gets its own kind and its own diagnostic
            // (§35.10: "A `with` over a choice-typed source is a compile
            // error naming the remedy (construct the case anew)").
            case ast::TypeDeclKind::Choice: return WithSourceKind::Choice;
            case ast::TypeDeclKind::Class:
            default: return WithSourceKind::Class;
        }
    }
    // A declaration-less Named TypeRef: a built-in (no user TypeDecl) or a
    // type PARAMETER (§2.3's bare-name rule).  The NAME tells them apart.
    const std::string_view n = rt->headName();
    if (isBuiltinRecordName(n)) return WithSourceKind::Record;
    if (isBuiltinClassName(n)) return WithSourceKind::Class;
    return WithSourceKind::Unknown;
}

// ── The DECLARED components of the built-in records whose `with` copy the
//    compiler mints ─────────────────────────────────────────────────────────

// How a component's DECLARED type is read — §5.1's replacement-value rule
// ("the replacement value must be assignable to the component's DECLARED
// type") is checked against it.
enum class BuiltinRecordComponentType {
    String,       // `string`
    Bool,         // `bool`
    Int,          // `int`
    Long,         // `long`
    Arg0,         // the record's FIRST type argument (`DictionaryEntry<K, V>`'s K)
    Arg1,         // the record's SECOND type argument (`DictionaryEntry<K, V>`'s V)
    Arg0Nullable, // the record's FIRST type argument, NULLABLE (`Range<T>`'s `T?`)
};

// How a component's VALUE is carried in the record's runtime layout.
//
//   Slot       — the component's value IS the slot (the #9445 model: the
//                record's slots ARE its declared components).
//   SlotAbsent — the slot holds the value and a FLAGS bit beside it says
//                whether the value is ABSENT (`Range<T>`'s open-ended sides —
//                spec §16.3: "`Start` and `End` are nullable; a `null`
//                endpoint indicates the range is open-ended on that side").
//   FlagBit    — the component's value IS one bit of the flags slot
//                (`Range<T>`'s `IsEndInclusive`).
//   Computed   — the component is RECOMPUTED, not stored (stdlib §9.8:
//                "`IsOpenEnded` and `IsEmpty` are recomputed"), so it has no
//                backing storage and is NOT a `with` target (§9.5, #878).
enum class BuiltinRecordComponentStorage {
    Slot,
    SlotAbsent,
    FlagBit,
    Computed,
};

// One DECLARED component of a built-in record: its name, the SLOT it occupies
// in the record's runtime layout (the slot order IS the declaration order),
// and how its declared type is read.
struct BuiltinRecordComponent {
    std::string_view name;
    int slot;
    BuiltinRecordComponentType type;
    // The slot the component's flags byte lives in (-1 when it has none).
    int flagsSlot = -1;
    // The bit within `flagsSlot` that carries the component's flag (-1 when it
    // has none).
    int flagsBit = -1;
    // How the component's value is carried (the plain-slot model is `Slot`).
    BuiltinRecordComponentStorage storage =
        BuiltinRecordComponentStorage::Slot;
    // A `with` may not put zero here: a constant zero is a compile error and
    // a computed one raises OverflowException (§16.4, §9.5: `Range<T>`'s
    // `Step`, which has no constructor to check it).
    bool rejectsZero = false;
};

// stdlib §4.8 — `public record DictionaryEntry<K, V>(Key: K, Value: V);`
// The runtime layout is `{K, V}` (LlvmBackend_Layout.cpp's Named case).
inline constexpr std::array<BuiltinRecordComponent, 2> kDictionaryEntryComponents = {{
    {"Key", 0, BuiltinRecordComponentType::Arg0},
    {"Value", 1, BuiltinRecordComponentType::Arg1},
}};

// spec §31.4 — `public record ExceptionInfo(TypeName: string, Message: string,
// StackTrace: string);`  The runtime layout is `{ptr,ptr,ptr}` — three
// consecutive `bz_string*` (the cause-chain element the runtime writes).
inline constexpr std::array<BuiltinRecordComponent, 3> kExceptionInfoComponents = {{
    {"TypeName", 0, BuiltinRecordComponentType::String},
    {"Message", 1, BuiltinRecordComponentType::String},
    {"StackTrace", 2, BuiltinRecordComponentType::String},
}};

// stdlib §2.15 — `public record JsonOptions(Indented: bool, IndentWidth: int,
// AllowTrailingCommas: bool, IgnoreUnknownFields: bool, MaxDepth: int);`
// The runtime layout is `{i1,i32,i1,i1,i32}` (jsonOptionsStructType).
inline constexpr std::array<BuiltinRecordComponent, 5> kJsonOptionsComponents = {{
    {"Indented", 0, BuiltinRecordComponentType::Bool},
    {"IndentWidth", 1, BuiltinRecordComponentType::Int},
    {"AllowTrailingCommas", 2, BuiltinRecordComponentType::Bool},
    {"IgnoreUnknownFields", 3, BuiltinRecordComponentType::Bool},
    {"MaxDepth", 4, BuiltinRecordComponentType::Int},
}};

// spec §16.3 / stdlib §9.8 — `public record Range<T>: IEnumerable<T>`, whose
// DECLARED auto-property surface is
//
//   public readonly property Start: T?;              // null if open-ended low
//   public readonly property End: T?;                // null if open-ended high
//   public readonly property Step: long;             // default 1; signed
//   public readonly property IsEndInclusive: bool;   // true for `..`, false for `..<`
//   public pure readonly property IsOpenEnded: bool; // RECOMPUTED
//   public pure readonly property IsEmpty: bool;     // RECOMPUTED
//
// The runtime layout is `{i64 start, i64 end, i64 step, i8 flags}`
// (LlvmBackend_impl.hpp's `rangeStructType`, §9.8/#499): each endpoint is its
// T value sign-extended to i64, and the flags byte carries bit 0 =
// IsEndInclusive, bit 1 = the start side is open, bit 2 = the end side is open
// (LlvmBackend_Exprs.cpp's RangeExpr lowering, §16.3/§16.4/#8637).
//
// `IsOpenEnded` and `IsEmpty` are RECOMPUTED (stdlib §9.8: "`IsOpenEnded` and
// `IsEmpty` are recomputed and therefore carry `pure` as the stated contract
// of a runtime-provided body"), so they have no backing storage and are not
// `with` targets (§9.5, #878).
inline constexpr std::array<BuiltinRecordComponent, 6> kRangeComponents = {{
    {"Start", 0, BuiltinRecordComponentType::Arg0Nullable, 3, 1,
     BuiltinRecordComponentStorage::SlotAbsent},
    {"End", 1, BuiltinRecordComponentType::Arg0Nullable, 3, 2,
     BuiltinRecordComponentStorage::SlotAbsent},
    {"Step", 2, BuiltinRecordComponentType::Long, -1, -1,
     BuiltinRecordComponentStorage::Slot, true},
    {"IsEndInclusive", 3, BuiltinRecordComponentType::Bool, 3, 0,
     BuiltinRecordComponentStorage::FlagBit},
    {"IsOpenEnded", -1, BuiltinRecordComponentType::Bool, -1, -1,
     BuiltinRecordComponentStorage::Computed},
    {"IsEmpty", -1, BuiltinRecordComponentType::Bool, -1, -1,
     BuiltinRecordComponentStorage::Computed},
}};

// The DECLARED components of the built-in record `head`; empty when `head` is
// not a built-in record whose copy the compiler mints.
inline std::span<const BuiltinRecordComponent> builtinRecordComponents(
    std::string_view head) {
    if (head == "DictionaryEntry") return kDictionaryEntryComponents;
    if (head == "ExceptionInfo") return kExceptionInfoComponents;
    if (head == "JsonOptions") return kJsonOptionsComponents;
    if (head == "Range") return kRangeComponents;
    return {};
}

// The DECLARED component `name` of the built-in record `head`; null when the
// record declares no such component.
inline const BuiltinRecordComponent* builtinRecordComponent(
    std::string_view head, std::string_view name) {
    for (const auto& c : builtinRecordComponents(head))
        if (c.name == name) return &c;
    return nullptr;
}

// fix #11173 (§9.1 / §31.4 / stdlib §4.8, v0.376): does the BUILT-IN record
// `head`'s RUNTIME LAYOUT consist of its declared components — one layout
// slot per component, in declaration order?
//
// §9.1: "Value equality (`=`, `<>`) based on all positional fields". The
// built-in records the spec / stdlib declare as `public record` —
// `ExceptionInfo` (spec §31.4), `DictionaryEntry<K, V>` (stdlib §4.8),
// `JsonOptions` (stdlib §2.15) — carry their components in plain slots, so
// their equality is the SAME per-member comparison a user record's is, each
// component read at its DECLARED type.
//
// A built-in record whose layout is NOT its components is not one: stdlib
// §9.8's `Range<T>` declares six components over four slots — the endpoints
// are `i64` slots with an open-ended FLAG bit beside them, `IsEndInclusive`
// is a bit of that flags byte, and `IsOpenEnded` / `IsEmpty` are RECOMPUTED
// (§9.8) — so the components table's `storage` column rules it out, and it
// keeps its own comparison (the `emitRangeStorageEquals` pair).
inline bool builtinRecordLayoutIsComponents(std::string_view head) {
    const auto comps = builtinRecordComponents(head);
    if (comps.empty()) return false;
    int expect = 0;
    for (const auto& c : comps) {
        if (c.storage != BuiltinRecordComponentStorage::Slot) return false;
        if (c.slot != expect) return false;
        ++expect;
    }
    return true;
}

// fix #11371 (§9.1 / §31.4 / stdlib §4.8 / stdlib §2.15, v0.376): is `rt` a
// BUILT-IN RECORD whose runtime layout IS its declared components — the ONE
// predicate the boxing (§8.6), the equality (§9.1) and the escape-analysis
// (§37.8) sites share, so the built-in family and the user family cannot
// drift (the built-in records carry no `ast::TypeDecl`, so every site that
// asked "is this a record?" through `TypeDeclKind::Record` missed them).
inline bool isBuiltinRecordWithComponents(const TypeRef* rt) {
    return isBuiltinRecordTypeRef(rt) &&
           builtinRecordLayoutIsComponents(builtinRecordName(rt));
}

// Does the compiler mint the §9.5 copy of this built-in record's storage?
// The intrinsic span records (stdlib §3.3 / §4.14 / §4.15 — their copy is
// minted from the shared `{ptr source, i32 start, i32 length}` struct, see
// sema/SpanFamily.hpp) and the families whose runtime layout is a plain struct
// (the components table above).  A built-in record outside those — the
// §2.5 / §2.6 / §7.4 / §10.0 value family — has no copy yet, so a `with` over
// it cannot be made.
inline bool builtinRecordCopyMinted(const TypeRef* rt) {
    if (!isBuiltinRecordTypeRef(rt)) return false;
    // The table is keyed by the record's NAME — the synthetic symbol's name or
    // the head name of a declaration-less Named TypeRef (`builtinRecordName`),
    // never `rt->headName()` alone: `Range<T>` can resolve to the synthetic
    // `builtinClassSym("Range")` (ModuleLoader.cpp's imported-name arm), whose
    // TypeRef carries no AST node, so `headName()` reads empty there.
    const std::string_view head = builtinRecordName(rt);
    // The NULLABLE spelling of `Range<T>` keeps the honest decline.  A
    // nullable source lowers to the tagged `{i8 hasValue, T}` carrier (§7.4),
    // whose slots are the CARRIER's — while the §9.5 copy mints the RECORD's
    // own slots — so the nullable copy is the #9445 nullable-carrier defect
    // (filed separately, out of this lane's scope).  The plain-slot families
    // reach that defect as the #9445 internal diagnostic; for `Range<T>`
    // reaching it produced a copy whose `ToString` SEGFAULTS the compiler
    // (measured), so the decline stands here instead.
    if (head == "Range" && rt->nullable) return false;
    return isIntrinsicSpanRecord(rt) || !builtinRecordComponents(head).empty();
}

}  // namespace bezel::sema
