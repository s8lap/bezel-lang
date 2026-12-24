#pragma once

// stdlib §5 LINQ operator overload table.
//
// fix #3726 (stdlib §5 `System.Collections.Linq`, v0.286) — exported from
// `ExprTypecheck.cpp` so `ExprTypecheck_Calls.cpp`'s `typeLinqOperator` can
// gate its name-only pass-through match on `(name, ce.args.size())`. The
// pre-fix lambda typed a `Where(1, 2)` / `Take(1, 2)` / `Where()` call as
// `IEnumerable<T>` unconditionally (the §5 name exemption in
// `kBuiltinCollectionLinqOperatorNames` is name-only, not arity-aware), so
// codegen's #2434/#2491 zero-init degradation notes let the call compile
// rc=0, link, and run with `count=0` — a silent zero-degrade on a LIVE
// stdlib §5 operator.
//
// The table itself predates this fix: it was `static` inside
// `ExprTypecheck.cpp` (consulted only by the §26.5 extension-ambiguity
// path, `lookupExtensionMember`). The fix hoists it into a header so the
// lazy-typing arms in `ExprTypecheck_Calls.cpp` can consult the SAME
// source of truth (a comment on the table already noted it "mirrors stdlib
// §5's listing" — that promise now reaches the two readers it was always
// meant for).
//
// The shape stays the same: one row per stdlib §5 overload (name + arity +
// `where` clause). The header is `inline constexpr` so the table has one
// definition across translation units (the existing `static` would collide
// with a non-static declaration here, and the table is small enough that
// the per-TU bloat of an `inline` storage is irrelevant).

#include <cstddef>
#include <string>
#include <string_view>

#include "sema/TypeRef.hpp"  // PrimitiveType — fix #7967's §5.1 INumber conformer set

namespace bezel::sema {

// fix #7967 (§26.5.1, v0.355): the ELEVEN §2.19 `INumber<T>` conformer
// primitives — the set stdlib §2.19 names exactly ("byte, sbyte, short,
// ushort, int, uint, long, ulong, float, double, decimal conform to all
// three"). `char` and `bool` are NOT conformers (`+` is not defined on
// either), and a nullable `T?` does not satisfy `T: INumber<T>`.
//
// This is the ONE definition of the set: `ExprTypecheck_Calls.cpp`'s
// `isNoSelectorAggregationElem` (the §5.1 `Sum()`/`Average()` result-type
// keying, #1836/#4695/#4730) forwards to it, and this file's §26.5.1
// applicability filter reads it — so the filter and the §5.1 gate can never
// disagree about which element types satisfy `T: INumber<T>`.
inline bool linqInumberConformerPrimitive(PrimitiveType p) {
    switch (p) {
        case PrimitiveType::Byte:  case PrimitiveType::SByte:
        case PrimitiveType::Short: case PrimitiveType::UShort:
        case PrimitiveType::Int:   case PrimitiveType::UInt:
        case PrimitiveType::Long:  case PrimitiveType::ULong:
        case PrimitiveType::Float: case PrimitiveType::Double:
        case PrimitiveType::Decimal:
            return true;
        default:
            return false;
    }
}

struct StdlibLinqOverload {
    const char* name;
    int arity;  // one entry per overload of `name` — name + arity match a
                // specific stdlib §5 method.
    const char* where;  // "" for the main `extension IEnumerable<T>` block;
                        // "where T: hashable" / "where T: IComparable<T>" /
                        // "where T: INumber<T>" for the constrained blocks.
                        // The §26.5 rule 4 diagnostic's "declared head
                        // including any where clause" wording (§26.5.1
                        // v0.278) applies uniformly to stdlib and user
                        // candidates — the where clause is part of the
                        // declared head, not a separate fact.
};

inline constexpr StdlibLinqOverload kStdlibLinqOverloads[] = {
    // Main `extension IEnumerable<T>` block (stdlib §5)
    // Filtering
    // fix #3559: `OfType` was removed from stdlib §5 at v0.284, so it is no
    // longer a row of the table this list mirrors.
    {"Where", 1, ""},
    // Projection
    {"Select", 1, ""}, {"SelectMany", 1, ""},
    // Quantifiers
    {"Any", 0, ""}, {"Any", 1, ""}, {"All", 1, ""},
    {"Count", 0, ""}, {"Count", 1, ""},
    // Element access
    {"First", 0, ""}, {"First", 1, ""},
    {"FirstOrNull", 0, ""}, {"FirstOrNull", 1, ""},
    {"Last", 0, ""}, {"Last", 1, ""},
    {"LastOrNull", 0, ""}, {"LastOrNull", 1, ""},
    {"Single", 0, ""}, {"Single", 1, ""},
    {"SingleOrNull", 0, ""}, {"SingleOrNull", 1, ""},
    {"ElementAt", 1, ""}, {"ElementAtOrNull", 1, ""},
    // Aggregation — selector forms (selector overloads live in the main
    // block; no-selector overloads live in §5.1's constrained blocks and
    // would each need a different `where` string; the ambiguity admission
    // is per overload, and no-selector overloads match an arity the user
    // could not have written for the selector form's receiver, so the
    // selector-only listing is the right scope for the table).
    {"Sum", 1, ""}, {"Min", 1, ""}, {"Max", 1, ""},
    {"Average", 1, ""}, {"Aggregate", 2, ""},
    // Ordering
    {"OrderBy", 1, ""}, {"OrderByDescending", 1, ""},
    {"ThenBy", 1, ""}, {"ThenByDescending", 1, ""},
    {"Reverse", 0, ""},
    // Slicing
    {"Take", 1, ""}, {"TakeWhile", 1, ""},
    {"Skip", 1, ""}, {"SkipWhile", 1, ""},
    // Combination
    {"Concat", 1, ""}, {"Zip", 2, ""},
    // Grouping
    {"GroupBy", 1, ""},
    // Materialization
    {"ToArray", 0, ""}, {"ToDictionary", 1, ""}, {"ToDictionary", 2, ""},

    // `extension IEnumerable<T> where T: hashable` block (stdlib §5)
    {"Contains", 1, "where T: hashable"},
    {"Distinct", 0, "where T: hashable"},
    {"Union", 1, "where T: hashable"}, {"Intersect", 1, "where T: hashable"},
    {"Except", 1, "where T: hashable"},
    {"ToSet", 0, "where T: hashable"},

    // `extension IEnumerable<T> where T: IComparable<T>` block (stdlib §5.1)
    // The no-selector Min/Max overloads live here, not the main block. The
    // selector forms are in the main block (above).
    {"Min", 0, "where T: IComparable<T>"},
    {"Max", 0, "where T: IComparable<T>"},
    {"MinOrNull", 0, "where T: IComparable<T>"},
    {"MaxOrNull", 0, "where T: IComparable<T>"},

    // `extension IEnumerable<T> where T: INumber<T>` block (stdlib §5.1) —
    // the no-selector Sum() AND Average() live here. Average's no-selector
    // form is what `a.Average()` on `Array<int>` lowers to (the pre-#3726
    // table omitted it, so the arity gate falsely rejected `a.Average()`);
    // Sum() and the `where T: IComparable<T>` Min/Max above are the same
    // pattern — the no-selector form is a SEPARATE §5.1 row, not a duplicate
    // of the §5 selector row.
    {"Sum", 0, "where T: INumber<T>"},
    {"Average", 0, "where T: INumber<T>"},
};

// Look up the matching overload. With `arity < 0` the lookup returns the
// FIRST entry for the name (used to find its `where` clause when arity
// is not the question); otherwise the `(name, arity)` pair must match
// exactly. Returns nullptr if no overload matches.
inline const StdlibLinqOverload* stdlibLinqLookup(std::string_view name,
                                                  std::ptrdiff_t arity) {
    if (arity < 0) {
        for (const auto& e : kStdlibLinqOverloads)
            if (name == e.name) return &e;
        return nullptr;
    }
    for (const auto& e : kStdlibLinqOverloads)
        if (name == e.name && e.arity == arity) return &e;
    return nullptr;
}

inline bool stdlibLinqMemberMatches(std::string_view name,
                                    std::ptrdiff_t arity) {
    return stdlibLinqLookup(name, arity) != nullptr;
}

// fix #10572 (stdlib §5 / §27.1.1 / §27.3, v0.361): the FUNCTION-TYPED
// argument each stdlib §5 operator takes — the callback — and the DECLARED
// formal stdlib §5 gives it.
//
// THE RULE. §27.1.1's last paragraph: "the admission of a **lambda literal**
// at a target-typed non-call position … is the one other site-typed bridge —
// the literal, like a formed reference, is typed at the site: its body's
// inferred return type converts to the target's return slot under §5.1, while
// **a written parameter type or return ascription is judged as a value's slot
// under this subsection** (§27.3)". §27.3's *Admission at a target-typed
// non-call position* says the same of the parameter type: "an explicitly
// written parameter type is judged as a value's parameter slot under §27.1.1:
// the target's parameter type must be identical to it or reach it as §27.1.1's
// parameter bullet states at a class, interface or `string` slot".
//
// A §5 operator's callback argument is a CALL ARGUMENT (spec §14.5 phase 2 /
// §22.6 *Lambda-literal arguments*), so the same rule governs it: the
// callback's WRITTEN parameter type is judged against the operator's DECLARED
// parameter slot. The §5 operators carry NO MethodDecl and NO MethodSymbol —
// the compiler provides them — so `checkArgsAgainstParams` (§22.5) never runs
// for them and their declared formals were never read: a callback whose
// written parameter type CONTRADICTED the source element type compiled clean
// and was then called through the one-argument trampoline with the WRONG types
// (issue #10572: `Array<int>.Select(lambda(x: string) => x)` compiled clean
// and SEGFAULTED).
//
// The rows below are stdlib §5's own declarations, transcribed — the operator
// name, the overload's arity, WHICH argument carries the callback, the
// stdlib's own parameter NAME for it (the diagnostic's wording names it), and
// the shape of its declared formal. They are a TABLE of the stdlib's
// signatures, not a copy of the rule: the rule itself is applied by ONE
// shared check (`ExprTC::checkLinqCallbackFormal`, which judges the argument
// with `checkAssignable` — the same house check a USER call's function-typed
// argument is judged with), so every row and every spelling answers with ONE
// rule and ONE wording.
//
// `Average` is listed with the SELECTOR shape: stdlib §5 declares SEVEN
// `Average(selector: (T) -> int): double` … `Average(selector: (T) ->
// decimal): decimal` overloads, whose RETURN slot is fixed per overload and
// whose overload is picked by the selector's own return type. The row judges
// the PARAMETER slot (T), which is the same in all seven; the return slot is
// not judged here (that is a different question — which of the seven
// overloads the selector's return selects — and this table does not answer
// it).
//
// fix #9862 / #10579 (stdlib §5 / §27.3 / §14.5 phase 2 / §5.1, v0.361):
// the RETURN slot is judged for the two shapes stdlib §5 FIXES it on — the
// PREDICATE's `bool` and `SelectMany`'s `IEnumerable<U>` — and left alone
// for the shapes stdlib §5 leaves INFERRED from the callback (`Select<U>`'s
// U, `OrderBy<TKey>`'s TKey, `Sum`/`Min`/`Max`'s U, `Zip`'s R,
// `ToDictionary`'s TKey/TValue, `GroupBy`'s TKey): there the callback's own
// return type IS the slot, so there is nothing to compare.
enum class LinqCallbackFormal {
    Predicate,  // (T) -> bool
    Selector,   // (T) -> U        — U is INFERRED from the callback
    Key,        // (T) -> TKey     — TKey is INFERRED from the callback
    Fold,       // (TAccum, T) -> TAccum
    Combine,    // (T, U) -> R     — R is INFERRED from the callback
    // fix #9862 / #10579 (stdlib §5, v0.361): `(T) -> IEnumerable<U>` — the
    // `SelectMany<U>` selector. U is INFERRED from the callback's return type
    // (§14.5 phase 2's unification), but the return type must REACH an
    // `IEnumerable` instantiation to bind it at all — so this shape has a
    // RETURN slot to judge where `Selector`/`Key`/`Combine` do not.
    SequenceSelector,  // (T) -> IEnumerable<U>
};

struct StdlibLinqCallback {
    const char* name;
    int arity;      // the §5 overload's arity — one row per overload
    int argIndex;   // which argument carries the callback
    const char* param;  // the stdlib's own parameter name for it
    LinqCallbackFormal formal;
};

inline constexpr StdlibLinqCallback kStdlibLinqCallbacks[] = {
    // Filtering — `Where(predicate: (T) -> bool): IEnumerable<T>`
    {"Where", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    // Projection — `Select<U>(selector: (T) -> U): IEnumerable<U>`,
    // `SelectMany<U>(selector: (T) -> IEnumerable<U>): IEnumerable<U>`
    {"Select", 1, 0, "selector", LinqCallbackFormal::Selector},
    {"SelectMany", 1, 0, "selector", LinqCallbackFormal::SequenceSelector},
    // Quantifiers — `Any(predicate: (T) -> bool): bool`,
    // `All(predicate: (T) -> bool): bool`,
    // `Count(predicate: (T) -> bool): int`
    {"Any", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"All", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"Count", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    // Element access — the PREDICATE forms of `First` / `FirstOrNull` /
    // `Last` / `LastOrNull` / `Single` / `SingleOrNull`
    {"First", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"FirstOrNull", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"Last", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"LastOrNull", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"Single", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"SingleOrNull", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    // Aggregation — the SELECTOR forms of `Sum` / `Min` / `Max` / `Average`
    {"Sum", 1, 0, "selector", LinqCallbackFormal::Selector},
    {"Min", 1, 0, "selector", LinqCallbackFormal::Selector},
    {"Max", 1, 0, "selector", LinqCallbackFormal::Selector},
    {"Average", 1, 0, "selector", LinqCallbackFormal::Selector},
    // Ordering — `OrderBy<TKey>(key: (T) -> TKey)` and its `Descending` /
    // `ThenBy` / `ThenByDescending` twins
    {"OrderBy", 1, 0, "key", LinqCallbackFormal::Key},
    {"OrderByDescending", 1, 0, "key", LinqCallbackFormal::Key},
    {"ThenBy", 1, 0, "key", LinqCallbackFormal::Key},
    {"ThenByDescending", 1, 0, "key", LinqCallbackFormal::Key},
    // Slicing — `TakeWhile(predicate: (T) -> bool)` /
    // `SkipWhile(predicate: (T) -> bool)`
    {"TakeWhile", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    {"SkipWhile", 1, 0, "predicate", LinqCallbackFormal::Predicate},
    // Combination — `Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R)`
    {"Zip", 2, 1, "combine", LinqCallbackFormal::Combine},
    // Grouping — `GroupBy<TKey>(key: (T) -> TKey)`
    {"GroupBy", 1, 0, "key", LinqCallbackFormal::Key},
    // Materialization — `ToDictionary<TKey>(key: (T) -> TKey)` and
    // `ToDictionary<TKey, TValue>(key: (T) -> TKey, value: (T) -> TValue)`
    {"ToDictionary", 1, 0, "key", LinqCallbackFormal::Key},
    {"ToDictionary", 2, 0, "key", LinqCallbackFormal::Key},
    {"ToDictionary", 2, 1, "value", LinqCallbackFormal::Selector},
    // Aggregation — `Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) ->
    // TAccum)`
    {"Aggregate", 2, 1, "fold", LinqCallbackFormal::Fold},
};

// Look up the §5 operator's callback row: the `(name, arity, argIndex)`
// triple must match exactly. Returns nullptr when the operator takes no
// callback at that argument position (a callback-free operator, or an
// argument that is not the callback).
inline const StdlibLinqCallback* stdlibLinqCallbackLookup(
    std::string_view name, std::ptrdiff_t arity, std::ptrdiff_t argIndex) {
    for (const auto& e : kStdlibLinqCallbacks)
        if (name == e.name && e.arity == arity && e.argIndex == argIndex)
            return &e;
    return nullptr;
}

// fix #10936 (stdlib §5, spec §14.2 *Interface conformance*, v0.376): the
// ORDERING operators' `TKey: IComparable<TKey>` refusal — ONE message.
//
// stdlib §5 declares `OrderBy<TKey>` / `OrderByDescending<TKey>` on
// `IEnumerable<T>` and `ThenBy<TKey>` / `ThenByDescending<TKey>` on
// `IOrderedEnumerable<T>`, each with the bound `where TKey:
// IComparable<TKey>`. The bound is decided in SEMA, at the call
// (`ExprTC::typeSatisfiesSelfComparable`); CODEGEN keeps the same refusal as
// its BACKSTOP, for the shapes sema cannot read (a key type that cannot be
// recovered from the key function at all).
//
// The two sites therefore share ONE text — a rule with one message — so the
// diagnostic a reader sees does not depend on which side caught it. The text
// is the one codegen has always reported, so the rows that pin it (the
// `expectKeyRejected` rows of `tests/codegen/orderby_key_types_8384_test.cpp`)
// keep their needle.
inline std::string stdlibLinqOrderKeyNotComparableMessage(
    std::string_view member) {
    return std::string("`.") + std::string(member) +
           "` (stdlib \xC2\xA7""5) requires its key type to implement "
           "`IComparable<TKey>` (`where TKey: IComparable<TKey>`); the key this "
           "function returns does not, so the sequence has no order to be put "
           "in. A numeric primitive, `char`, `decimal`, `string`, `DateTime`, "
           "`TimeSpan`, `DateOnly`, `TimeOnly`, `Guid`, and a class, record, "
           "interface or enum that implements `IComparable<Self>` are orderable; "
           "`bool`, a nullable type (spec \xC2\xA7""14.2: a type bound implies a "
           "non-null type argument) and a type that declares no `CompareTo` are "
           "not. Return an orderable key (for example `int(flag)` for a `bool`, "
           "or `value ?? fallback` for a nullable).";
}

// fix #10936 (stdlib §5, spec §14.2 *Interface conformance*, v0.376): the §5
// SELECTOR `Min<U>` / `Max<U>` refusal — ONE message.
//
// stdlib §5 declares
//
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//     public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//
// and the bound is read by TWO layers: SEMA decides it at the call (the §5
// selector gate, `ExprTC::linqSelectorComparableUnsatisfied`), and CODEGEN
// keeps the same refusal as its BACKSTOP, for the shapes sema cannot read.
//
// The two sites therefore share ONE sentence — a rule with one message — so
// the diagnostic a reader sees does not depend on which side caught it (the
// #1463 name-list-skew lesson: two readers of one rule must not disagree
// about the same element type). Only the trailing clause differs: it names
// the layer's own reason (why SEMA says the type does not reach the
// interface, why CODEGEN says the `CompareTo` could not be dispatched),
// which is the one fact the two layers know differently.
//
// `typeName` is the offending result type's spelling, and both callers pass
// the SAME spelling of it (the head name), so the two layers name the same
// type the same way.
inline std::string stdlibLinqSelectorResultNotComparableMessage(
    std::string_view member, std::string_view typeName,
    std::string_view reason) {
    return std::string(member) +
           "(selector) requires the selector's result type to satisfy "
           "`U: IComparable<U>`; `" +
           std::string(typeName) + "` does not conform to `IComparable<" +
           std::string(typeName) + ">` — " + std::string(reason);
}

// SEMA's reason: the bound is the SELF-recurrence (§14.2's *Interface
// conformance* rules 1-3 read `U: IComparable<U>` as "the type reaches
// `IComparable` AT ITS OWN TYPE ARGUMENTS"; §14.1's substitution is what
// tells `Box<int>` from `Box<string>`).
inline constexpr std::string_view
    kLinqSelectorResultNotComparableReasonConformance =
        "the bound is the SELF-recurrence (spec \xC2\xA7""14.2 *Interface "
        "conformance*, \xC2\xA7""14.1): the type must reach `IComparable` at "
        "its OWN type arguments (stdlib \xC2\xA7""5 / #10936).";

// CODEGEN's reason: the member the bound asks for could not be dispatched —
// the lowering limitation that belongs to the shapes only CODEGEN can decide.
inline constexpr std::string_view
    kLinqSelectorResultNotComparableReasonDispatch =
        "its `CompareTo` could not be resolved for dispatch (stdlib "
        "\xC2\xA7""5 / \xC2\xA7""2.8, spec \xC2\xA7""14.2).";

}  // namespace bezel::sema
