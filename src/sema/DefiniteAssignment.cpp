#include "sema/DefiniteAssignment.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "common/AwaitScan.hpp"  // forEachSyncSubExpr — F5 #4694 stored-GroupBy declines
#include "common/BuiltinRegistry.hpp"  // isReservedBuiltinTypeName / isHeapPointerReferenceBuiltin — fix #4025
#include "sema/EnumValues.hpp"  // enumHasZeroConstant — §7.9 / §17.11 enum row (#3072)
#include "sema/GenericParams.hpp"  // bareTypeParamFieldIsSevenNineStrict — §7.10 (#10182)
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeResolution.hpp"  // typeHasNoDefault — §7.9 / §17.11 defaultable, #4419

namespace bezel::sema {

namespace {

// fix #4025 / §7.9: a builtin class/interface type (e.g. `Mutex`, `Semaphore`,
// `Lock`, `StringBuilder`, `IEnumerable<T>`, `Task<T>`) resolves with
// `rt->declaration == nullptr` because the compiler has no parsed AST body for
// it — the BuiltinRegistry snapshot (src/common/BuiltinRegistry.cpp) holds the
// authority on its name and arity instead. Such a type IS still class-typed (a
// heap-pointer reference), so a non-nullable field/auto-prop of that type
// MUST count as §7.9-strict — otherwise it compiles clean with no initializer
// and SIGSEGVs on first use, since `new Mutex()` is not implicit.
//
// The predicate returns true exactly when the type's head name is a heap-pointer
// builtin — i.e. it is in `kHeapPointerReferenceBuiltins`, the same table the
// existing value-shaped-half check (`Ownership.cpp`'s
// `isReservedBuiltinTypeName(n) && !isHeapPointerReferenceBuiltin(n)`) consults
// at line 4227. Genuine generic type parameters (`T` in a generic class) are
// NOT in either builtin set, so this returns false for them — matching the
// pre-#4025 behavior on that population. Value-shaped builtins (`Range`,
// `DateTime`, `Guid`, the span shapes, `JsonOptions`, `ExceptionInfo`) are
// in `kNonHeapReservedBuiltins` but NOT in `kHeapPointerReferenceBuiltins`,
// so they also return false — they have a value-typed default and §7.9 does
// not require them to be assigned.
//
// BUILTIN EXCEPTIONS (§31, the `kBuiltinExceptionHierarchy` rows like
// `Exception`, `IOException`, `ArgumentException`) live OUTSIDE both
// `kHeapPointerReferenceBuiltins` and `kNonHeapReservedBuiltins` — they are
// heap-allocated class types with no parsed `ast::TypeDecl` body, so they
// resolve with `rt->declaration == nullptr` AND are absent from the heap-
// pointer table this predicate otherwise consults. As the
// `IOException`/etc. cases for #4025's predicate gap, treating them as
// NOT-class-typed silently skipped the §7.9 strict-storage check, so a
// `public E: IOException;` field with no initializer compiled clean and
// SIGSEGVed on first use. `isBuiltinExceptionName(n)` (BuiltinRegistry.hpp
// :478) is the predicate that recognizes them.
//
// `headName()` returns the alias-transparent head (TypeRef.hpp:80), so a type
// alias `type MyMutex = Mutex;` still classifies correctly: the alias
// resolution passes through to "Mutex" at type-resolution time.
bool isBuiltinClassTypeRef(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    if (rt->declaration) return false;
    std::string_view n = rt->headName();
    if (n.empty()) return false;
    if (common::isBuiltinExceptionName(n)) return true;
    // narrow #7792 (stdlib §7.4, spec §7.9, v0.355): `TextWriter` is an
    // abstract class, so a non-nullable `TextWriter` field has no default.
    // Its slot is the i32 descriptor of a standard stream (not in the heap-
    // pointer table), and a zero slot wrote silently to descriptor 0.
    if (n == "TextWriter") return true;
    return common::isReservedBuiltinTypeName(n) &&
           common::isHeapPointerReferenceBuiltin(n);
}



// ---------- §22.7 (v0.184) construction-time `this`-observation helpers ------
//
// The observation gate (§22.7 rule 1) is satisfied only where every field the
// declaring class must explicitly initialize is definitely assigned. That set
// is exactly §7.9's non-nullable *reference*-typed fields without an
// initializer (fields with an initializer count as assigned at body entry;
// value-typed fields have a defined default) — plus, per §7.9 v0.247, a
// zero-less enum field (the enum CARVE-OUT, see §17.11: an enum without a
// declared zero-valued constant has no well-defined default, so its storage
// is likewise §7.9-strict). Mirrors ownership's isNonNullableReferenceField
// (the O9 field-DA check) — same classification, so the observation gate and
// the field-DA obligation stay in lock-step. The R-2 deferred rows
// (records with non-nullable reference fields, inline arrays of non-nullable
// reference elements, owning inline arrays) are intentionally NOT folded in
// here — landing the enum row alone keeps the fix narrowly scoped (#3072).
//
// fix #10441 (§7.9, §15.1, §17.11, v0.361): of those three rows, the two
// INLINE-ARRAY rows are now folded in: "Inline-array fields take this rule
// through their element type. An inline-array field is defaultable exactly
// when its element type is (§17.11 — the owning forms included)". The
// record row (a field whose type is a record with a non-defaultable
// component) stays deferred — it is not this fix's scope (it lands in fix
// #10539, below).
//
// §7.9 (v0.361) / §17.11 (v0.361): the §7.9 must-initialize classification of
// a STORAGE TYPE — the ONE place the field screen and the auto-property
// screen below ask the question, so the two cannot drift.
//
// §22.7 (v0.361) is why the two are the SAME question: "Direct field
// assignments and reads, and **auto-property** assignments and reads
// (compiler-known storage, §23.1 — each is the backing field's assignment or
// read, and the assignment counts toward the gate), are not observations —
// they keep their existing definite-assignment rules (§28.8.1, constructors
// paragraph)." An auto-property's backing storage IS a field, so §7.9's
// must-initialize rule reaches it exactly as it reaches the field.
//
// `rt` is the resolved, NON-NULLABLE type of the storage; `owner` is the
// declaration the storage belongs to — fix #10182 (§7.10, §7.9, v0.361): a
// storage of BARE type `T`, one of `owner`'s own type parameters, is
// §7.9-strict unless `owner`'s clauses on `T` establish defaultable
// (`bareTypeParamFieldIsSevenNineStrict`, sema/GenericParams.hpp).
//
// fix #10441 (§7.9, §15.1, §17.11, v0.361): of the three R-2 deferred rows
// named above, the two INLINE-ARRAY rows are folded in here: "Inline-array
// fields take this rule through their element type. An inline-array field is
// defaultable exactly when its element type is (§17.11 — the owning forms
// included)". The record row (a field whose type is a record with a
// non-defaultable component) stays deferred — it is not this fix's scope (it
// lands in fix #10539, below).
//
// fix #10527 (§7.9, §15.1, §17.11, §22.7, v0.361): the AUTO-PROPERTY screen
// reaches this function too, so the auto-property pair mirrors the field pair
// instead of keeping its own copy of the type-kind switch. That copy had NO
// inline-array arm at all, so an auto-property of an inline-array type
// (`public property P: [3]Cell;`) was admitted with no initializer and no
// assigning constructor, and the array's element slots had no default — the
// first read of `b.P[0]` read an unset reference (issue #10527's measured
// repro). The field twin `public v: [3]Cell;` was refused by #10441's fix
// all along.
//
// fix #10539 (§7.9, §9.9, §17.11, §22.7, v0.361): the last of the three
// deferred rows — the CONSTRUCTOR-ONLY-RECORD row — is folded in here too,
// so the auto-property screen carries it exactly as the field screen does.
// It lived in the field screen alone, so `public property P: Port;` (Port a
// constructor-only record) compiled clean with no initializer and no
// assigning constructor, and the backing slot was then observed unset
// (issue #10539's measured repro). The field twin `public v: Port;` was
// refused by #4699's fix all along.
static bool sevenNineStrictStorageType(const TypeRef* rt, SemaContext& ctx,
                                        const ast::TypeDecl& owner) {
    switch (rt->kind) {
        case TypeRef::Kind::Primitive:
            return rt->primitive == PrimitiveType::String ||
                   rt->primitive == PrimitiveType::Object;
        case TypeRef::Kind::Function:
            return true;
        case TypeRef::Kind::Named:
            // fix #10182 (§7.10, v0.361): "A field ... of bare type `T`
            // under an unconstrained parameter — or of any type the
            // constraints in scope do not establish defaultable — follows
            // §7.9's non-nullable-reference rules (must-initialize, no
            // vacuous `null` default)". Decided before the builtin arm
            // below: a parameter may share a builtin's NAME
            // (`class Box<Stopwatch>`), and the resolver's binding, not
            // the name, says which one this is.
            if (!rt->declaration && rt->isResolvedTypeParam()) {
                if (std::optional<bool> strict =
                        bareTypeParamFieldIsSevenNineStrict(owner,
                                                            rt->headName()))
                    return *strict;
                return false;
            }
            // fix #4025 / §7.9: a builtin class/interface type with no
            // parsed AST body (e.g. `Mutex`, `Semaphore`, `IEnumerable<T>`)
            // classifies as §7.9-strict — see isBuiltinClassTypeRef above.
            // Previously this `if (!rt->declaration) return false;` early-out
            // silently skipped every heap-pointer builtin, so a non-nullable
            // field/auto-prop of that type compiled with no initializer and
            // SIGSEGVed on first use (issue #4025's measured repro).
            if (!rt->declaration) return isBuiltinClassTypeRef(rt);
            // fix #3072 / §7.9 / §17.11: a zero-less enum has no
            // well-defined default — `default(E)` is ill-formed for it
            // (and zero-fill leaves the slot holding an undeclared value, in
            // violation of §5.4's invariant). Treat it as §7.9-strict so the
            // constructor must assign it on every normal-exit path. An enum
            // whose declared-value set is incomplete (a non-constant
            // initializer, already diagnosed) is NOT rejected: enumHasZero
            // Constant returns nullopt and the conservative posture is to
            // accept — matching §17.11's `defaultIllFormed` arm.
            if (rt->declaration->kind == ast::TypeDeclKind::Enum) {
                std::optional<bool> hasZero =
                    enumHasZeroConstant(*rt->declaration);
                return hasZero && !*hasZero;
            }
            // fix #10539 (§9.9, v0.307, proposal 0107; §7.9, §17.11, §22.7,
            // v0.361): a constructor-only record has no well-defined zero
            // value (§17.11's "Not defaultable" list names it directly) — so
            // default initialization of `R`-typed storage (§7.9) leaves the
            // slot holding a value with no constructor behind it, in
            // violation of §9.9's provenance property. §7.9-strict: the
            // constructor must assign it on every normal-exit path. The
            // record's fields may all be defaultable value types (the
            // cycle-23 s9_9_0006 case is exactly that — `record Port {
            // readonly property Value: int; … }`), so this is NOT covered by
            // the existing "fields non-defaultable" chain (which would
            // otherwise subsume it).
            //
            // fix #10539: this row now lives in the SHARED classification
            // above, so the AUTO-PROPERTY screen reaches it too — §22.7
            // makes an auto-property's backing storage a field, so §7.9's
            // must-initialize rule reaches it exactly as it reaches the
            // field (issue #10539's measured repro: `public property P:
            // Port;` compiled clean with no initializer and no assigning
            // constructor, and the backing slot was then observed unset).
            if (rt->declaration->kind == ast::TypeDeclKind::Record &&
                recordIsConstructorOnly(rt->declaration)) {
                return true;
            }
            return rt->declaration->kind == ast::TypeDeclKind::Class ||
                   rt->declaration->kind == ast::TypeDeclKind::Interface;
        case TypeRef::Kind::InlineArray:
            // fix #10231 (§7.10, v0.361): "or of any type the constraints
            // in scope do not establish defaultable (§17.11; an inline array
            // `[3]T` among them)". The array's ELEMENTS are the storage: an
            // element of bare type `T` is a non-nullable reference with no
            // default value, so §7.9's must-initialize rule reaches the
            // storage — the constructor must initialize it. A `[3]T?` element
            // array keeps the previous answer (the R-2 deferred row is not
            // this fix's scope).
            if (std::optional<bool> strict =
                    bareTypeParamInlineArrayIsSevenNineStrict(owner, rt))
                return *strict;
            // fix #10441 (§7.9, §15.1, §17.11, v0.361): "Inline-array
            // fields take this rule through their element type. An
            // inline-array field is defaultable exactly when its element
            // type is (§17.11 — the owning forms included)". So the array's
            // SLOTS are the storage: an element of a NON-defaultable type
            // (a non-nullable class type is the common case) leaves the
            // slots with no default, and §7.9's must-initialize rule reaches
            // the storage — the constructor must assign it. A `[3]Cell?`
            // element array (a nullable element — every nullable type is
            // defaultable, §17.11) and a `[3]int` element array (a
            // defaultable value type) keep the previous answer.
            //
            // The element's defaultability is read from the SHARED §17.11
            // authority — `sema::typeHasNoDefault`, the same one the LOCAL
            // rule reads for `var a: [3]Cell;` (§7.9, #4419) — so the
            // storage rule and the local rule agree by construction, and the
            // recursion into a record element's own components (§17.11's
            // "a record any of whose declared fields is not defaultable")
            // comes from the one place that already decides it.
            //
            // The owning form is the same rule: §15.1.1's own example says
            // "Non-null owned slots; no default slots, so initialized
            // explicitly (§7.9)" — `[N owned]Cell` has a non-nullable class
            // element, so it is §7.9-strict; `[N owned]Cell?` has a
            // nullable element, so it stays defaultable (§17.11 admits
            // `default([16 owned]Connection?)`).
            return typeHasNoDefault(rt->arrayElement, ctx);
        default:
            return false;  // Unit, Error → value/unknown
    }
}

// The §7.9-strict classification of a FIELD's storage. `owner` is the
// declaration the field belongs to (fix #10182, §7.10, §7.9, v0.361) — the
// rule sevenNineStrictStorageType above reads.
//
// fix #10539 (§9.9, v0.307, proposal 0107; §7.9, §17.11, §22.7, v0.361):
// #4699's CONSTRUCTOR-ONLY-RECORD row used to live here, in the field
// screen only, so the auto-property screen never carried it (issue
// #10539's measured repro: `public property P: Port;` compiled clean with
// no initializer and no assigning constructor). The row now lives in the
// SHARED classification sevenNineStrictStorageType above, so the field
// screen and the auto-property screen cannot drift — §22.7 makes an
// auto-property's backing storage a field. This screen's own verdict is
// unchanged: a Record declaration is neither a type parameter, nor a
// builtin, nor an enum, so the row fires at the same place it did before.
bool isSevenNineStrictField(const ast::FieldDecl& f, SemaContext& ctx,
                            const ast::TypeDecl& owner) {
    for (auto m : f.modifiers)
        if (m == "static") return false;
    if (f.initializer) return false;  // assigned at body entry
    if (!f.type) return false;
    auto* rt = ctx.resolvedType(*f.type);
    if (!rt || rt->nullable) return false;
    return sevenNineStrictStorageType(rt, ctx, owner);
}

// §22.7 (v0.184): a non-nullable-reference *auto-property* without an
// initializer is §7.9-strict backing storage too (§22.7: "auto-property
// assignments and reads … each is the backing field's assignment or read"), so
// it joins the observation gate's needing-set exactly like a field. Indexers,
// static, and initialized auto-properties are excluded (the last is assigned at
// entry). A computed (block/expression-bodied) property has no backing storage
// and is not counted. fix #3072: the enum CARVE-OUT (zero-less enum) is
// treated as §7.9-strict for the same reason as a field — auto-prop storage
// mints an undeclared value at construction when zero-filled.
//
// fix #4018 / §12.5 (found fixing #4012): the `abstract` shorthand
// (`abstract property Name: T;`) parses with this exact same
// `bodyKind == Auto` but has NO backing storage at all — a subclass supplies
// the real implementation. Before this fix `runConstructor`'s caller (below)
// added such a property's name to `fieldsNeedingInit_` for EVERY constructor
// of the ABSTRACT class that declared it, so an abstract base class with any
// explicit constructor false-rejected on "constructor does not initialize
// non-nullable field `Name`" even though there is no field `Name` to
// initialize — the very shape the closed sibling fix #4012 (Ownership.cpp's
// `isNonNullableReferenceAutoProp`) had already excluded on its own path.
// Uses the shared `isAbstractPropertyShorthand` (sema/Symbol.hpp) rather than
// a third copy of the modifier scan.
//
// fix #10527 (§7.9, §15.1, §17.11, §22.7, v0.361): the auto-property screen
// now asks sevenNineStrictStorageType above the SAME question the field
// screen asks. Before this fix it kept its own copy of the type-kind switch —
// and that copy had NO inline-array arm at all (its `default:` arm answered
// "value/unknown" for `TypeRef::Kind::InlineArray`), so an auto-property of
// an inline-array type (`public property P: [3]Cell;`) was admitted with no
// initializer and no assigning constructor, and the array's element slots had
// no default. §22.7 makes an auto-property's backing storage a field, so
// §7.9's must-initialize rule — and §7.10's bare-type-parameter row — reach
// it exactly as they reach the field (issue #10527).
//
// fix #10539 (§7.9, §9.9, §17.11, §22.7, v0.361): the auto-property screen
// now asks the CONSTRUCTOR-ONLY-RECORD question too — the row #4699's fix
// carried in the FIELD screen alone. So an auto-property of a
// constructor-only record type (`public property P: Port;`) is §7.9-strict
// backing storage: the constructor must assign it on every normal-exit path,
// and the §7.9 diagnostic names the §9.9 reason (the field twin's exact
// diagnostic). §9.9's provenance property and §17.11's "Not defaultable"
// list make a constructor-only record's storage undefaultable, and §22.7
// makes an auto-property's backing storage a field — so the rule reaches it
// exactly as it reaches the field (issue #10539).
bool isSevenNineStrictAutoProp(const ast::PropertyDecl& p, SemaContext& ctx,
                                const ast::TypeDecl& owner) {
    if (p.bodyKind != ast::PropertyBodyKind::Auto) return false;
    if (p.isIndexer || p.autoInitializer) return false;
    if (isAbstractPropertyShorthand(p)) return false;
    for (auto m : p.modifiers)
        if (m == "static") return false;
    if (!p.type) return false;
    auto* rt = ctx.resolvedType(*p.type);
    if (!rt || rt->nullable) return false;
    return sevenNineStrictStorageType(rt, ctx, owner);
}

// fix #4699 (§9.9, v0.307, proposal 0107): does the type of this field /
// auto-property carry the §9.9 constructor-only derived property? Used by
// the `fieldsNeedingInit_` push sites below to populate
// `constructorOnlyTypedFields_`, the set `checkCtorFieldCompletion`
// consults to name the §9.9 reason in the §7.9 diagnostic. Mirrors the
// `isSevenNineStrict*Field` shape: the field's own resolved type, not
// its declaration's nominal form. Returns false when the field has no
// resolvable type, when the type is not a Record, or when the record is
// not constructor-only.
static bool fieldTypeIsConstructorOnlyRecord(const ast::FieldDecl& f,
                                             SemaContext& ctx) {
    if (!f.type) return false;
    const TypeRef* rt = ctx.resolvedType(*f.type);
    if (!rt || rt->nullable) return false;
    if (rt->kind != TypeRef::Kind::Named || !rt->declaration) return false;
    if (rt->declaration->kind != ast::TypeDeclKind::Record) return false;
    return recordIsConstructorOnly(rt->declaration);
}
static bool propTypeIsConstructorOnlyRecord(const ast::PropertyDecl& p,
                                            SemaContext& ctx) {
    if (!p.type) return false;
    const TypeRef* rt = ctx.resolvedType(*p.type);
    if (!rt || rt->nullable) return false;
    if (rt->kind != TypeRef::Kind::Named || !rt->declaration) return false;
    if (rt->declaration->kind != ast::TypeDeclKind::Record) return false;
    return recordIsConstructorOnly(rt->declaration);
}

// fix #4015 / §7.9: the STATIC twin of isSevenNineStrictField above — §7.9's
// own text requires assignment "in every constructor (for instance fields) or
// in the static constructor (for static fields)" generically, and nothing in
// DefiniteAssignment.cpp or Ownership.cpp screened the static case at all: a
// non-nullable, non-defaultable `static readonly` field with no static
// constructor and no field initializer compiled clean and SIGSEGVed on first
// read, identically for a class and a record (issue #4015). A separate
// function rather than a `wantStatic` parameter on isSevenNineStrictField
// itself, deliberately: the type-kind switch below is IDENTICAL to
// isSevenNineStrictField's, so the two functions differ only in which
// `static` reading they require, but this file's static- and instance-field
// no-ctor screens are used by different callers (checkStaticNoCtorField
// Completion below vs. checkRecordNoCtorFieldCompletion/runConstructor/
// runRecordConstructor) with no shared call site that would benefit from a
// single parameterized function, and keeping them separate means neither
// reads its own boolean argument backwards at a call site.
bool isSevenNineStrictStaticField(const ast::FieldDecl& f, SemaContext& ctx) {
    bool isStatic = false;
    for (auto m : f.modifiers)
        if (m == "static") { isStatic = true; break; }
    if (!isStatic) return false;
    if (f.initializer) return false;  // assigned at body entry
    if (!f.type) return false;
    auto* rt = ctx.resolvedType(*f.type);
    if (!rt || rt->nullable) return false;
    switch (rt->kind) {
        case TypeRef::Kind::Primitive:
            return rt->primitive == PrimitiveType::String ||
                   rt->primitive == PrimitiveType::Object;
        case TypeRef::Kind::Function:
            return true;
        case TypeRef::Kind::Named:
            // fix #4025 / §7.9: see isSevenNineStrictField above — the same
            // builtin-class carve-out applies to static fields.
            if (!rt->declaration) return isBuiltinClassTypeRef(rt);
            if (rt->declaration->kind == ast::TypeDeclKind::Enum) {
                std::optional<bool> hasZero =
                    enumHasZeroConstant(*rt->declaration);
                return hasZero && !*hasZero;
            }
            // fix #4699 (§9.9, v0.307, proposal 0107): a constructor-only
            // record has no well-defined zero value (§17.11's "Not
            // defaultable" list names it directly) — so default
            // initialization of `R`-typed storage (§7.9) leaves the slot
            // holding a value with no constructor behind it, in violation
            // of §9.9's provenance property. §7.9-strict: the constructor
            // must assign it on every normal-exit path. The fields may all
            // be defaultable value types (the cycle-23 s9_9_0006 case is
            // exactly that — `record Port { readonly property Value: int; … }`),
            // so this is NOT covered by the existing "fields non-defaultable"
            // chain (which would otherwise subsume it).
            if (rt->declaration->kind == ast::TypeDeclKind::Record &&
                recordIsConstructorOnly(rt->declaration)) {
                return true;
            }
            return rt->declaration->kind == ast::TypeDeclKind::Class ||
                   rt->declaration->kind == ast::TypeDeclKind::Interface;
        default:
            return false;  // Unit, InlineArray, Error → value/unknown
    }
}

// fix #4015 / §7.9: the STATIC auto-property twin, mirroring
// isSevenNineStrictStaticField exactly as isSevenNineStrictAutoProp mirrors
// isSevenNineStrictField. Deliberately its OWN function rather than a
// parameter on isSevenNineStrictAutoProp: per the R15 landmine note (#4018/
// #4020, still open), `abstract property Name: T;` (§12.5) parses with the
// SAME PropertyBodyKind::Auto a real auto-property gets, so any predicate
// walking auto-properties must exclude `abstract` explicitly or it
// misclassifies a signature-only member as backing storage needing
// assignment. MEASURED: `static abstract property Name: T;` is independently
// rejected ("static member `Name` may not be virtual, abstract, or override
// (§12.1)", TypeResolution_Checks.cpp:597/789/914) before this pass ever
// runs, so requiring `isStatic` already excludes every case this predicate
// could reach in a program that compiles this far. The explicit `abstract`
// exclusion below is kept anyway so this function reads as self-evidently
// correct against the landmine without relying on that separate, differently
// -scoped rejection remaining in place.
bool isSevenNineStrictStaticAutoProp(const ast::PropertyDecl& p,
                                      SemaContext& ctx) {
    if (p.bodyKind != ast::PropertyBodyKind::Auto) return false;
    if (p.isIndexer || p.autoInitializer) return false;
    bool isStatic = false, isAbstract = false;
    for (auto m : p.modifiers) {
        if (m == "static") isStatic = true;
        else if (m == "abstract") isAbstract = true;
    }
    if (!isStatic || isAbstract) return false;
    if (!p.type) return false;
    auto* rt = ctx.resolvedType(*p.type);
    if (!rt || rt->nullable) return false;
    switch (rt->kind) {
        case TypeRef::Kind::Primitive:
            return rt->primitive == PrimitiveType::String ||
                   rt->primitive == PrimitiveType::Object;
        case TypeRef::Kind::Function:
            return true;
        case TypeRef::Kind::Named:
            // fix #4025 / §7.9: see isSevenNineStrictField above — the same
            // builtin-class carve-out applies to static auto-properties.
            if (!rt->declaration) return isBuiltinClassTypeRef(rt);
            if (rt->declaration->kind == ast::TypeDeclKind::Enum) {
                std::optional<bool> hasZero =
                    enumHasZeroConstant(*rt->declaration);
                return hasZero && !*hasZero;
            }
            // fix #4699 (§9.9, v0.307, proposal 0107): see the parallel
            // arm in `isSevenNineStrictStaticField` above — same property,
            // same rule. A static auto-property's backing storage follows
            // the same provenance contract as a static field's, so a
            // constructor-only record type demands the static initializer /
            // static-constructor path.
            if (rt->declaration->kind == ast::TypeDeclKind::Record &&
                recordIsConstructorOnly(rt->declaration)) {
                return true;
            }
            return rt->declaration->kind == ast::TypeDeclKind::Class ||
                   rt->declaration->kind == ast::TypeDeclKind::Interface;
        default:
            return false;
    }
}

// True when `e` is the bare `this`/`base` keyword (stored as an IdentifierExpr
// with the keyword lexeme, per Parser_Exprs §22.3).
bool isNamedIdent(const ast::Expr& e, std::string_view n) {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e);
    return id && id->name == n;
}

// fix #8787 (§29.3): does `body` contain a `yield`, making its method an
// iterator? `yield` is a statement (grammar A.6), so only the statement-list
// owners can hide one; a lambda body is its own scope and is not descended
// into. Kept in lockstep with the ownership pass's `bodyContainsYield` and
// codegen's `Emitter::containsYield`, which decide the same question.
bool stmtsContainYield(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    for (const auto& s : body) {
        if (!s) continue;
        if (dynamic_cast<const ast::YieldStmt*>(s.get())) return true;
        if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            if (stmtsContainYield(ifs->ifBranch.body)) return true;
            for (const auto& el : ifs->elifBranches)
                if (stmtsContainYield(el.body)) return true;
            if (ifs->hasElse && stmtsContainYield(ifs->elseBody)) return true;
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            if (stmtsContainYield(ws->body)) return true;
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            if (stmtsContainYield(fs->body)) return true;
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            if (stmtsContainYield(db->body)) return true;
        } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            if (stmtsContainYield(ts->body)) return true;
            for (const auto& arm : ts->catches) {
                const ast::Stmt* ab = arm.body.get();
                if (dynamic_cast<const ast::YieldStmt*>(ab)) return true;
                if (auto* adb = dynamic_cast<const ast::DoEndBlock*>(ab))
                    if (stmtsContainYield(adb->body)) return true;
            }
            if (stmtsContainYield(ts->finallyBody)) return true;
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s.get())) {
            for (const auto& arm : cs->arms)
                if (stmtsContainYield(arm.stmts)) return true;
        }
    }
    return false;
}

// §22.7 rule 2: a `virtual`/`override`/`abstract` member (dispatching family).
bool methodIsVirtualFamily(const MethodSymbol& ms) {
    for (auto m : ms.modifiers)
        if (m == "virtual" || m == "override" || m == "abstract") return true;
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(ms.decl))
        return md->bodyKind == ast::MethodBodyKind::Abstract;
    return false;
}
bool propIsVirtualFamily(const PropertySymbol& ps) {
    for (auto m : ps.modifiers)
        if (m == "virtual" || m == "override" || m == "abstract") return true;
    return false;
}

// §19.3/§19.6: an unguarded `_` (DiscardPattern) or unconstrained `var x`
// (BindingPattern with no type annotation, no `when` guard) matches any value —
// a trivial catch-all arm. Duplicated here rather than reused because
// ExprTypecheck.cpp's identically-named helper has internal (anonymous-
// namespace) linkage in that translation unit. Deliberately narrow — it
// recognizes only the two syntactic forms the spec calls out, not a full
// enum/bool coverage proof — so the CaseStmt join below stays conservative: a
// case lacking this explicit catch-all always carries a live no-match fall-
// through path (§19.6), never accidentally exhaustive. fix #1681
bool caseArmIsUnguardedCatchAll(const ast::CaseArm& arm) {
    if (arm.guard) return false;
    const ast::Pattern* p = arm.pattern.get();
    if (dynamic_cast<const ast::DiscardPattern*>(p)) return true;
    if (auto* bp = dynamic_cast<const ast::BindingPattern*>(p))
        return bp->type == nullptr;
    return false;
}

// fix #1753 / §17.x, §22.3, §22.7: join the per-branch definitely-assigned
// sets of an if/try/case, intersecting *only* the branches that do NOT provably
// diverge (throw/return). A branch flagged `terminated[i]` reaches no path to
// the join point, so — per "definitely assigned on every REACHING path" — it
// must contribute nothing to the join; including it wrongly shrinks the
// intersection and over-rejects (`if c then x:=1 else return end; _:=x`, or the
// field analog before a `this`-observation). A branch that falls through is
// still intersected, so a genuinely-unassigned read on some live path is still
// caught (no under-reject). If *every* branch diverges the join is unreachable;
// fall back to the whole-branch intersection (prior behavior) so no dead-code
// read that previously passed regresses — soundness is unaffected there because
// no reachable path observes the result. `entry` is used only for the
// degenerate no-branch case.
//
// fix #5335: templated on the set's element type. It joins BOTH the local
// tracker (keyed by declaration identity since #5335) and the field trackers
// (still keyed by name); the join logic is identical for the two, so one
// template serves both rather than duplicating the algorithm.
template <class Set>
Set joinLiveBranches(const std::vector<Set>& outs,
                     const std::vector<bool>& terminated, const Set& entry) {
    Set result;
    bool any = false;
    for (std::size_t i = 0; i < outs.size(); ++i) {
        if (i < terminated.size() && terminated[i]) continue;  // diverging arm
        if (!any) {
            result = outs[i];
            any = true;
        } else {
            Set tmp;
            for (auto n : result)
                if (outs[i].count(n)) tmp.insert(n);
            result = std::move(tmp);
        }
    }
    if (any) return result;
    if (outs.empty()) return entry;
    // All branches diverge → unreachable join; preserve prior full intersection.
    result = outs.front();
    for (std::size_t i = 1; i < outs.size(); ++i) {
        Set tmp;
        for (auto n : result)
            if (outs[i].count(n)) tmp.insert(n);
        result = std::move(tmp);
    }
    return result;
}

// fix #2187 / §22.8: join the per-branch *may-be-assigned* sets of an
// if/try/case for the readonly single-assignment tracker. Where the §7.9/§22.7
// definite-assignment tracker above uses INTERSECTION (a field is assigned only
// where assigned on every reaching path), single-assignment enforcement needs
// the dual: a readonly field is *possibly already assigned* after the construct
// if it was assigned on ANY live branch that reaches the join — a UNION over the
// non-terminated branches. A branch that provably diverges (throw/return)
// reaches no join, so its assignments cannot cause a later double-assign on a
// path that flows past the construct — excluding it (parallel to
// joinLiveBranches) is what keeps `if c then _f:=a; return; else end; _f:=b;`
// accepted (the only live path never assigned `_f`). Each branch out already
// starts from `entry` (the caller reset it), so the union is ⊇ entry. If every
// branch diverges the join is unreachable; return entry (value irrelevant, no
// reachable assignment follows).
std::unordered_set<std::string_view> joinUnionLive(
    const std::vector<std::unordered_set<std::string_view>>& outs,
    const std::vector<bool>& terminated,
    const std::unordered_set<std::string_view>& entry) {
    std::unordered_set<std::string_view> result;
    bool any = false;
    for (std::size_t i = 0; i < outs.size(); ++i) {
        if (i < terminated.size() && terminated[i]) continue;  // diverging arm
        for (auto n : outs[i]) result.insert(n);
        any = true;
    }
    if (!any) return entry;
    return result;
}

// §22.3 (fix #2595, #2631): does this parameter list declare a callee-side
// `out` parameter (plain `out` or `out owned`)? The `out var` spelling is a
// caller-side inline-declaration modifier, never a parameter mode — same
// exclusion MethodDA::seedOutParams makes. Forward-declared so the lambda-body
// walk in MethodDA::visitExpr's LambdaExpr arm (#2631) can gate on it without
// having to inline the predicate; the canonical definition is below the
// MethodDA class.
bool hasOutParam(const std::vector<ast::Param>& params);

// Per-method walker. The state is the set of locally-declared names
// that have been definitely assigned at the current program point.
// Names enter the set when:
//   * a LocalDecl with an initializer is processed,
//   * an AssignmentStmt sets a previously-declared local,
//   * an out-argument is passed to a call (§22.3 — definitely-assigned after),
//   * a `for` loop's iteration variable is introduced.
//
// Out-parameters of the current method are seeded into declared_ (not
// assigned_) so they start unassigned. They must be assigned on every
// exit path (§22.3 callee-side check — fix #925).
//
// Reads consult the set; an IdentifierExpr that names a local declared
// in the current scope set (or any nested scope along the walk) but
// *not* in the assigned set is reported.
class MethodDA {
public:
    explicit MethodDA(SemaContext& ctx) : ctx_(ctx) {}

    // fix #5335 (§7.9 / §21.1 / §21.6, v0.313): the DA key of a local read or
    // write. Sema mints ONE `LocalSymbol` per local declaration and resolves
    // every reference to the scope-correct one; each such symbol's `decl`
    // field points at the AST node that introduced the local (`LocalDecl`,
    // `LocalConstDecl`, `ForStmt`, or the `IdentifierExpr` of an inline
    // `out var`). That node is a unique, stable identity for the DECLARATION,
    // and — crucially — it is available at BOTH ends: directly at the
    // declaration site (which already holds the node) and at a read/write
    // site by following `exprSymbol` to the symbol's `decl`. So the two sides
    // agree without any extra table, and two same-named locals in different
    // blocks get different keys.
    //
    // Returns nullptr when sema resolved no local for this occurrence (an
    // unresolved reference, or a parameter — a parameter is not a local and is
    // not DA-tracked); the caller then falls back to `nameKey`.
    static const ast::Node* localDeclNode(const SemaContext& ctx,
                                          const ast::Expr& e) {
        Symbol* s = ctx.exprSymbol(e);
        if (!s) return nullptr;
        auto* ls = dynamic_cast<LocalSymbol*>(s);
        return ls ? ls->decl : nullptr;
    }

    // Run the walker. `params` lists the method's parameters. By-value
    // and `ref` params are definitely-assigned on entry (the caller
    // bound them). `out` params are NOT assigned on entry — the callee
    // must assign them on every exit path (§22.3); they are seeded into
    // `declared_` (so reads are tracked) but not into `assigned_`.
    void run(const std::vector<ast::Param>& params,
             const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        seedOutParams(params);
        for (const auto& s : body) {
            if (s) visitStmt(*s);
        }
        // §22.3 fall-off check: if control can reach the end of the method
        // without a return/throw, every out-param must be assigned.
        if (!terminated_) checkOutParams(/*span=*/nullptr);
    }

    // §22.3 (v0.236, fix #2595): an EXPRESSION-bodied method `=> E;` has
    // exactly one normal-completion path, and the value it returns is `E` —
    // semantically the `return E;` the block form would spell. The walker was
    // never entered for this body kind (checkMember gated on
    // MethodBodyKind::Block), so an `out` parameter on an expression-bodied
    // method was never seeded and checkOutParams never ran: `method F(out n:
    // int): int => 5;` was ADMITTED, and the caller's recipient was left
    // holding unassigned storage — §22.3: "The callee must assign every `out`
    // parameter on every normal-completion (return) path … failing to do so is
    // a compile error."
    //
    // The check is a walk, NOT a blanket rejection of `out` on expression
    // bodies: an expression body CAN discharge the obligation by passing the
    // parameter on as an `out` argument (`=> Helper(out n)` — a §22.3
    // assignable storage location, since within the callee an `out` parameter
    // "denotes a callee-local slot"). That shape compiles and works today, so
    // rejecting `out` at the declaration would be a false reject on working
    // code. Walking `E` and then running the ordinary §22.3 check at the single
    // return point gives exact parity with the block form: `visitExpr` marks an
    // `out`-argument operand assigned and reports a read of a still-unassigned
    // out parameter, so `=> Helper(out n)` is accepted, `=> 5` and `=> n + 1`
    // are rejected with the same diagnostics their `return …;` counterparts
    // already produce.
    void runExpressionBody(const std::vector<ast::Param>& params,
                           const ast::Expr& body) {
        seedOutParams(params);
        sawUnanalyzedForm_ = false;
        visitExpr(body);
        // §17.12: "`throw` is an expression … Valid in any expression
        // position." §22.3 exempts it: "a path that exits by `throw` carries
        // no assignment obligation". A `=> throw E;` body therefore has NO
        // normal-completion path and owes nothing — exactly like the block
        // form's `throw E;`, whose ThrowStmt arm sets `terminated_` and is
        // skipped by the fall-off check at the end of `run`. Route the
        // expression form through the SAME `terminated_` gate rather than
        // adding a second exemption mechanism.
        //
        // Set here, on the BODY node, and deliberately NOT inside visitExpr's
        // ThrowExpr arm: a `throw` nested in a sub-expression does not
        // terminate the enclosing statement (`(if c then 1 else throw E)`
        // completes normally on the `then` path), so setting the flag there
        // would suppress legitimate fall-off §22.3 rejections on the BLOCK
        // path. Only a body that IS the throw diverges unconditionally.
        if (dynamic_cast<const ast::ThrowExpr*>(&body)) terminated_ = true;
        // §22.3: report only when the walk actually understood the whole body.
        // visitExpr has no arm for several composite forms (see
        // `sawUnanalyzedForm_`), and an `out` argument nested inside one is
        // invisible to it — reporting there would be a FALSE REJECT on code
        // that does discharge the obligation. Staying silent restores exactly
        // the pre-fix behavior for those shapes (they were never checked at
        // all) rather than inventing a wrong answer.
        if (!terminated_ && !sawUnanalyzedForm_)
            checkOutParams(&body.span.begin);
    }

    // No-param overload for destructors (which have no params).
    void run(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        for (const auto& s : body) {
            if (s) visitStmt(*s);
        }
        // No out-params to check.
    }

    // §22.7 (v0.184): walk a constructor body with construction-time
    // `this`-observation checking layered onto the ordinary local
    // definite-assignment walk. `klass` is the declaring class (for the
    // §7.9-strict field set, the sealed/abstract status, and rule 2). The walk
    // is the same flow-sensitive pass as `run`; the extra state is
    // `ctorMode_`/`assignedFields_`/`fieldsNeedingInit_` (see visitStmt/
    // visitExpr for where observations are gated).
    void runConstructor(const ast::ConstructorDecl& cd,
                        const ast::TypeDecl& klass) {
        ctorMode_ = true;
        roCtorMode_ = true;  // fix #2187: readonly single-assignment tracking
        bool sealed = false, abstract = false;
        for (auto m : klass.modifiers) {
            if (m == "sealed") sealed = true;
            if (m == "abstract") abstract = true;
        }
        classSealedNonAbstract_ = sealed && !abstract;
        // fix #2187 / §22.8: readonly INSTANCE fields that carry a field
        // initializer are assigned at step 2 — before a non-chaining ctor's body
        // runs — so a body assignment to one is a SECOND assignment. Collect
        // them here; they are seeded into `readonlyMaybeAssigned_` after the
        // chaining decision below (a `this(...)`-chaining ctor skips step 2, so
        // its initializers did not run in THIS ctor — see the seeding site).
        std::vector<std::string_view> readonlyInitialized;
        for (const auto& m : klass.members) {
            if (auto* f = dynamic_cast<const ast::FieldDecl*>(m.get())) {
                if (isSevenNineStrictField(*f, ctx_, klass)) {
                    fieldsNeedingInit_.push_back(f->name);
                    if (fieldTypeIsConstructorOnlyRecord(*f, ctx_))
                        constructorOnlyTypedFields_.insert(f->name);
                }
                bool isStatic = false, isReadonly = false;
                for (auto mod : f->modifiers) {
                    if (mod == "static") isStatic = true;
                    else if (mod == "readonly") isReadonly = true;
                }
                if (isReadonly && !isStatic && f->initializer)
                    readonlyInitialized.push_back(f->name);
            } else if (auto* p =
                           dynamic_cast<const ast::PropertyDecl*>(m.get())) {
                if (isSevenNineStrictAutoProp(*p, ctx_, klass)) {
                    fieldsNeedingInit_.push_back(p->name);
                    if (propTypeIsConstructorOnlyRecord(*p, ctx_))
                        constructorOnlyTypedFields_.insert(p->name);
                }
            }
        }
        // Seed out-params (constructors normally have none; kept for parity
        // with run() so an out-carrying ctor, if ever admitted, is checked).
        for (const auto& p : cd.params) {
            if (!p.name.empty() && p.modifier.rfind("out", 0) == 0 &&
                p.modifier.rfind("out var", 0) != 0) {
                outParams_.insert(p.name);
                // fix #5335: an `out` PARAMETER has no LocalSymbol (an
                // `ast::Param` is not a Node and sema mints no local for it),
                // so it keys by the name-interned fallback — matching the
                // read/write sites, which fall back the same way whenever
                // `resolvedLocal` yields null for a parameter reference.
                declared_.insert(nameKey(p.name));
            }
        }
        // §22.7 rule 1, chaining position: the `base(...)`/`this(...)` call is
        // the body's first statement (Node.hpp: CtorChain surfaces as an
        // ExpressionStmt of a CallExpr on `this`/`base`). Its arguments run
        // before any field of the declaring class is assigned, so any
        // observation of `this` there is an error. After a `this(...)` chain the
        // chained-to constructor has discharged every §7.9-strict field, so the
        // gate is satisfied on body entry; after `base(...)` (or the implicit
        // `base()`) the field initializers run but the needing-set is still
        // unassigned (the body must assign it).
        std::size_t startIdx = 0;
        bool isThisChain = false;
        if (const ast::CallExpr* chain = getChainingCall(cd, isThisChain)) {
            startIdx = 1;
            inChainingPosition_ = true;
            for (const auto& a : chain->args) visitCallArg(a);
            inChainingPosition_ = false;
            if (isThisChain) {
                for (auto n : fieldsNeedingInit_) assignedFields_.insert(n);
            }
        }
        // fix #2187 / §22.8: seed initializer-carrying readonly fields as
        // already-assigned for a base/implicit-base ctor (its field initializers
        // ran as step 2). A `this(...)`-chaining ctor SKIPS step 2 — its
        // initializers ran in the chained-to ctor — so seeding from initializers
        // here would be wrong; the chained-to ctor's own single-assignment is
        // checked when THAT ctor is walked. (Cross-ctor once-ness — a chaining
        // ctor re-assigning a field the chained-to ctor already set — is the
        // residual noted in the commit; this slice enforces within-ctor and
        // initializer+body once-ness, which closes the probe-confirmed exploit.)
        if (!isThisChain)
            for (auto n : readonlyInitialized) readonlyMaybeAssigned_.insert(n);
        for (std::size_t i = startIdx; i < cd.body.size(); ++i) {
            if (cd.body[i]) visitStmt(*cd.body[i]);
        }
        if (!terminated_) {
            checkOutParams(/*loc=*/nullptr);
            // §7.9 (Appendix C.1): the constructor's fall-off is a normal-exit
            // path — every non-nullable field must be definitely assigned here.
            // Reported at the constructor's own location (there is no falling-
            // off statement to point at).
            checkCtorFieldCompletion(&cd.span.begin);
        }
    }

    // fix #2187 / §22.8: walk a STATIC constructor body with readonly
    // single-assignment enforcement — the static analogue of runConstructor's
    // readonly tracking. §7.4 narrows `static readonly` fields too ("instance or
    // static"), so a double assignment in a static constructor is the same
    // soundness hole as the instance case. There is no instance under
    // construction, so none of §22.7's `this`-observation gating applies (this
    // walk stays in the ordinary local-DA regime, `ctorMode_` false); static
    // constructors take no parameters. `static readonly` fields carrying a
    // static field initializer run before the static-ctor body (§22.12), so they
    // are seeded as already-assigned, exactly like the instance initializer case.
    //
    // fix #4015 / §7.9: this walk previously tracked ONLY the readonly
    // single-assignment obligation (`roCtorMode_`), never the field-
    // completion obligation §7.9's own text states for a static constructor
    // ("assignment ... in the static constructor, for static fields") — so a
    // static readonly field a declared static constructor simply never got
    // around to assigning (every live path, not merely a double-assign) fell
    // off the end unset, and reading it back SIGSEGVed exactly as the
    // no-static-ctor-at-all case did (MEASURED: `static constructor() {
    // Other := 5; }` with `Other` unrelated to `static readonly Shared:
    // Widget;` compiled clean and crashed identically to no static
    // constructor at all). `staticCtorMode_` reuses the SAME two class-
    // agnostic mechanisms `recordCtorMode_` already reuses for records
    // (fix #4001's own comment on `runRecordConstructor` names them: marking
    // a store toward `assignedFields_`, and the fall-off completeness check)
    // — never `ctorMode_` itself, so none of the §22.7 this-observation
    // gating (which reads `ctorMode_` specifically, never `recordCtorMode_`
    // or this flag) is pulled in; a static constructor has no `this` to
    // observe. Callable for BOTH a class's and a record's static constructor
    // — nothing in this body is class- or record-specific — so checkMember's
    // ConstructorDecl dispatch below routes `cd->isStatic && inRecord`
    // through this same function, closing a second, separate gap that
    // existed alongside the field-completion one: a record's static
    // constructor previously matched NONE of checkMember's typed branches
    // and fell to the untyped `da.run` path, so it got no readonly single-
    // assignment tracking either (MEASURED: a record static constructor that
    // assigned the same `static readonly` field twice compiled with no
    // §22.8 diagnostic, run silently taking the second value — issue #4015's
    // repro sibling, closed by this same routing rather than filed
    // separately since it is the identical missing-dispatch-branch root
    // cause).
    void runStaticConstructor(const ast::ConstructorDecl& cd,
                              const ast::TypeDecl& klass) {
        roCtorMode_ = true;
        staticCtorMode_ = true;
        staticCtorType_ = &klass;
        for (const auto& m : klass.members) {
            if (auto* f = dynamic_cast<const ast::FieldDecl*>(m.get())) {
                // fix #4015 / §7.9: a static field with no initializer is
                // the same §7.9-strict-storage shape isSevenNineStrictField
                // classifies for an instance field — isSevenNineStrictStatic
                // Field is its static-required twin (see its comment).
                if (isSevenNineStrictStaticField(*f, ctx_)) {
                    fieldsNeedingInit_.push_back(f->name);
                    if (fieldTypeIsConstructorOnlyRecord(*f, ctx_))
                        constructorOnlyTypedFields_.insert(f->name);
                }
                if (!f->initializer) continue;
                bool isStatic = false, isReadonly = false;
                for (auto mod : f->modifiers) {
                    if (mod == "static") isStatic = true;
                    else if (mod == "readonly") isReadonly = true;
                }
                if (isStatic && isReadonly)
                    readonlyMaybeAssigned_.insert(f->name);
            } else if (auto* p = dynamic_cast<const ast::PropertyDecl*>(
                           m.get())) {
                // fix #4015 / §7.9: the static auto-property analogue —
                // "auto-property assignments and reads ... each [are] the
                // backing field's assignment or read" (§22.7) applies to a
                // static auto-property's backing storage exactly as to an
                // instance one.
                if (isSevenNineStrictStaticAutoProp(*p, ctx_)) {
                    fieldsNeedingInit_.push_back(p->name);
                    if (propTypeIsConstructorOnlyRecord(*p, ctx_))
                        constructorOnlyTypedFields_.insert(p->name);
                }
            }
        }
        for (const auto& s : cd.body) {
            if (s) visitStmt(*s);
        }
        if (!terminated_) {
            // fix #4015 / §7.9 (Appendix C.1): the static constructor's
            // fall-off is a normal-exit path too — every §7.9-strict static
            // field/auto-property must be assigned by every live path
            // through it, mirroring runConstructor's/runRecordConstructor's
            // own call.
            checkCtorFieldCompletion(&cd.span.begin);
        }
    }

    // fix #2207 / §22.8: walk a record (value-type) instance-constructor body
    // with readonly single-assignment enforcement. §22.8 says "A field declared
    // in a class or record may include an initializer" and the readonly
    // single-assignment rule it states (§7.4/#2116 depend on it) applies to
    // records too. Class ctors get the check via runConstructor; static ctors
    // via runStaticConstructor. A record's authored ctor previously fell to
    // the plain `da.run` path with `roCtorMode_` false, so `_f := a; _f := b;`
    // inside a record ctor compiled — and §7.4/#2116 narrowing applies to
    // record readonly fields too, so the #2187 exploit (a stored-lambda
    // ambient fact derefing a value the ctor later nulled) reproduced on
    // records (probe-confirmed SEGV in `lam$0`). Enable readonly tracking
    // WITHOUT importing §22.7 rule 2's dispatch gating (`checkVirtualDispatch`
    // stays `ctorMode_`-only: records have no base-first-construction/virtual-
    // dispatch footgun, being implicitly sealed with no base class, §9.6) —
    // but, per fix #4001, WITH the §7.9 field-completion obligation itself
    // (`recordCtorMode_`), and, per fix #4014, WITH rule 1's this-observation
    // gate too (`gateObservation`/`visitCtorCall`/`visitCtorMemberAccess` all
    // key on `ctorMode_ || recordCtorMode_`) — rule 1's hazard, an ordinary
    // instance call/property read of a not-yet-assigned field through `this`,
    // is independent of inheritance and reproduces identically on a record's
    // own sealed, non-virtual methods (issue #4014, three measured SIGSEGV
    // repros: an instance-call observation, a computed-property observation,
    // and `this` passed as a bare argument — none diagnosed before that fix):
    // §7.9's own text is generic ("every non-nullable field must be either
    // assigned … or given a field initializer") and §9.4 states outright that
    // a record constructor's stores are "governed by §22.8's once-only and
    // §7.9's definite-assignment machinery" — a record body field or
    // auto-property left unset by every constructor is exactly the same
    // unset-non-nullable-field state §7.9 forbids for a class, and reading it
    // back through a `new R(...)` value SIGSEGVs identically (issue #4001,
    // three measured repros: an explicit body field, a `readonly property`
    // auto-property, and an explicit user constructor that simply never
    // assigns the field — none diagnosed before this fix). INSTANCE readonly
    // fields carrying an initializer run as step 2 before a non-chaining
    // ctor's body (§22.8), so they are seeded as already-assigned exactly as
    // in runStaticConstructor; a `this(...)`-chaining ctor skips step 2 (its
    // initializers ran in the chained-to ctor), so the seeding is suppressed
    // in that case — mirroring runConstructor's choice, and (fix #4001) the
    // chained-to constructor's own §7.9 obligation already discharged every
    // needing-init field, so this constructor seeds them pre-assigned too,
    // exactly as runConstructor does for classes. Cross-ctor once-ness for
    // `readonly` (a chaining ctor re-assigning a field the chained-to ctor
    // already assigned) is the #2206 route B residual, out of scope here.
    void runRecordConstructor(const ast::ConstructorDecl& cd,
                              const ast::TypeDecl& rec) {
        roCtorMode_ = true;
        recordCtorMode_ = true;
        std::vector<std::string_view> readonlyInitialized;
        for (const auto& m : rec.members) {
            if (auto* f = dynamic_cast<const ast::FieldDecl*>(m.get())) {
                // fix #4001 / §7.9: a record body field is the same storage
                // shape isSevenNineStrictField already classifies for a
                // class field — the predicate reads only the field's own
                // modifiers/type/initializer, nothing class-specific.
                if (isSevenNineStrictField(*f, ctx_, rec)) {
                    fieldsNeedingInit_.push_back(f->name);
                    if (fieldTypeIsConstructorOnlyRecord(*f, ctx_))
                        constructorOnlyTypedFields_.insert(f->name);
                }
                if (!f->initializer) continue;
                bool isStatic = false, isReadonly = false;
                for (auto mod : f->modifiers) {
                    if (mod == "static") isStatic = true;
                    else if (mod == "readonly") isReadonly = true;
                }
                if (!isStatic && isReadonly)
                    readonlyInitialized.push_back(f->name);
            } else if (auto* p = dynamic_cast<const ast::PropertyDecl*>(
                           m.get())) {
                // fix #4001 / §7.9 / §22.7: "auto-property assignments and
                // reads … each [are] the backing field's assignment or
                // read" — a record's auto-property backing storage is the
                // §7.9 obligation §7.9's "Default initialization" subsection
                // states for any non-defaultable storage, record or class.
                if (isSevenNineStrictAutoProp(*p, ctx_, rec)) {
                    fieldsNeedingInit_.push_back(p->name);
                    if (propTypeIsConstructorOnlyRecord(*p, ctx_))
                        constructorOnlyTypedFields_.insert(p->name);
                }
            }
        }
        // fix #4067 / §22.3, mirroring runConstructor: seed the record
        // constructor's own `out` parameters as declared-but-unassigned so
        // `checkOutParams` (called at fall-off below) can enforce that every
        // one is definitely assigned on every normal-completion path. A
        // record constructor's `out` parameter was previously never seeded
        // here at all, so it silently received NO §22.3 checking (measured:
        // a record constructor falling off with an unassigned `out`
        // parameter compiled clean, while the identical class shape was
        // already correctly rejected).
        for (const auto& p : cd.params) {
            if (!p.name.empty() && p.modifier.rfind("out", 0) == 0 &&
                p.modifier.rfind("out var", 0) != 0) {
                outParams_.insert(p.name);
                // fix #5335: an `out` PARAMETER has no LocalSymbol (an
                // `ast::Param` is not a Node and sema mints no local for it),
                // so it keys by the name-interned fallback — matching the
                // read/write sites, which fall back the same way whenever
                // `resolvedLocal` yields null for a parameter reference.
                declared_.insert(nameKey(p.name));
            }
        }
        std::size_t startIdx = 0;
        bool isThisChain = false;
        // fix #4060 / §22.7 rule 1 / §22.3 / §29.11: a record's own
        // `this(...)`/`base(...)` chain-call arguments got NO
        // definite-assignment walk at all before this fix —
        // `getChainingCall`'s return value was discarded and the argument
        // list itself was never visited by anything. Mirror runConstructor's
        // identical block above: gate the chaining position (so
        // `gateObservation`'s in-chaining-position branch fires once
        // `recordCtorMode_` reaches it, fix #4014) and visit every argument
        // through `visitCallArg`, which additionally picks up the ordinary
        // local-DA, §22.3 out-param, and §29.11 lazy-consumption tracking
        // `visitCallArg` already performs for every OTHER call's arguments —
        // all of which were silently skipped for a record's chain-call
        // arguments specifically.
        if (const ast::CallExpr* chain = getChainingCall(cd, isThisChain)) {
            startIdx = 1;
            inChainingPosition_ = true;
            for (const auto& a : chain->args) visitCallArg(a);
            inChainingPosition_ = false;
            if (isThisChain) {
                // fix #4001, mirroring runConstructor: a `this(...)`-chained-to
                // record constructor has already discharged every §7.9-strict
                // field on its own normal-exit path (checked when THAT
                // constructor is walked), so this constructor's body starts with
                // them all assigned.
                for (auto n : fieldsNeedingInit_) assignedFields_.insert(n);
            }
        }
        if (!isThisChain)
            for (auto n : readonlyInitialized)
                readonlyMaybeAssigned_.insert(n);
        for (std::size_t i = startIdx; i < cd.body.size(); ++i) {
            if (cd.body[i]) visitStmt(*cd.body[i]);
        }
        if (!terminated_) {
            // fix #4067 / §22.3, mirroring runConstructor exactly (including
            // its `nullptr` location argument — runConstructor's own
            // out-param check reports at SourceLocation{} too, an existing
            // wart in the class path this fix does not attempt to correct).
            checkOutParams(/*loc=*/nullptr);
            // fix #4001 / §7.9 (Appendix C.1): the constructor's fall-off is
            // a normal-exit path too — mirrors runConstructor's own call.
            checkCtorFieldCompletion(&cd.span.begin);
        }
    }

private:
    SemaContext& ctx_;
    // fix #5335 (§7.9 / §21.1 / §21.6, v0.313): `declared_` / `assigned_` are
    // keyed by a DECLARATION IDENTITY, not by a name. A block local that
    // shadows an outer local is a DIFFERENT variable (§21.6: "Locals declared
    // in a block are visible only until the matching `end`"; §21.1: a local's
    // scope is "the innermost enclosing statement block"), so a write to the
    // inner one must not mark the outer one assigned. The key is the AST node
    // that INTRODUCED the local (see `localDeclNode`): unique per declaration,
    // and reachable from both the declaration site and any read/write of that
    // local. Two same-named locals in different blocks therefore get different
    // keys, and a write to the inner one no longer discharges the outer one's
    // §7.9 obligation.
    //
    // A name-keyed entry remains for the sites where sema resolved no local at
    // all (an unresolved reference, an `out` parameter seeded from a `Param`
    // that carries no LocalSymbol). Those are interned through `nameKey`,
    // which yields a stable, separately-allocated token that can never alias
    // an AST node — the two come from distinct allocations.
    using DaKey = const void*;
    using DaSet = std::unordered_set<DaKey>;
    // fix #5335: the fallback key for a site where sema resolved no local — an
    // `out` PARAMETER (`ast::Param` carries no symbol, and §22.3's obligation is
    // on the parameter, not on a block local) or an unresolved reference.
    // Interned to a stable, separately-allocated token so it can never alias an
    // AST node: the two come from distinct allocations, and the tokens outlive
    // every copy of `declared_`/`assigned_` because this MethodDA owns them.
    DaKey nameKey(std::string_view n) {
        auto it = nameKeys_.find(n);
        if (it != nameKeys_.end()) return it->second;
        // `new std::string` (not a string_view into the source buffer) so the
        // token address is stable for the walk regardless of buffer lifetime.
        auto* tok = new std::string(n);
        nameTokenStore_.emplace_back(tok);
        DaKey k = static_cast<DaKey>(tok);
        nameKeys_.emplace(n, k);
        return k;
    }
    // The key for a declaration site: the introducing AST node when the
    // declaration has one, else the name-keyed fallback. `node` may be null
    // (a declaration form sema anchors no LocalSymbol on).
    DaKey declKey(const ast::Node* node, std::string_view n) {
        return node ? static_cast<DaKey>(node) : nameKey(n);
    }
    std::unordered_map<std::string_view, DaKey> nameKeys_;
    std::vector<std::unique_ptr<std::string>> nameTokenStore_;
    // `declared_` records every local introduced in this method. `assigned_`
    // records those also known-assigned at the current point. A read of a
    // local in declared_ but not assigned_ is a diagnostic.
    DaSet declared_;
    DaSet assigned_;
    // out-parameter names that must be assigned on every exit path (§22.3).
    std::unordered_set<std::string_view> outParams_;
    // #1226 / §29.11: lazy LINQ bound vars that are definitely consumed at
    // the current program point (consumed = enumerated by a for-in or a
    // terminal op).  A second for-in over a definitely-consumed lazy var is
    // a compile error.  Tracking uses intersection semantics at branch joins
    // (parallel to assigned_): a var is "definitely consumed" only when it
    // is consumed on every path reaching the current point.
    //
    // fix #8787: keyed by the DECLARATION (`declKey`, as `assigned_` is since
    // #5335), not by the name, so a block-local binding that reuses a spent
    // binding's name (§21.6) starts with its own enumeration right.
    DaSet consumedLazy_;
    // fix #8787 (§29.8 / §29.11, v0.359): the locals bound to the iterable an
    // iterator method mints over an `owned` parameter, mapped to that method's
    // name for the diagnostic. §29.8: such an iterable "is single-consumption,
    // under exactly §29.11's rule for a lazy query", so these share
    // `consumedLazy_` with the lazy queries above. Their type is the declared
    // `IEnumerable<T>`, never the lazy sentinel, so provenance — the
    // initializer is a direct call to such a method — is the only signal.
    std::unordered_map<const ast::Node*, std::string_view> singleUseIterables_;
    // terminated_ = true when the current path ends unconditionally via
    // return/throw — used to suppress the fall-off out-param check on
    // unreachable tails (conservative: only set for top-level or all-
    // branch termination; partial-branch termination leaves it false so
    // the fall-off check runs on the live path).
    bool terminated_ = false;

    // §22.3 (fix #2595): set by visitExpr's fall-through when it meets an Expr
    // form it has no arm for and that is not a childless leaf — currently
    // `InterpolatedStringExpr`, `RangeExpr`, `CaseExpr`. An `out` argument
    // nested in one is invisible to the walk, so `runExpressionBody` declines
    // to run the §22.3 check rather than report an assignment it simply could
    // not see. Reset per expression-body walk; read ONLY by runExpressionBody
    // (the block-bodied path is unaffected).
    bool sawUnanalyzedForm_ = false;

    // §22.7 (v0.184) construction-time `this`-observation checking. Active only
    // while walking a constructor body (runConstructor). The observation gate
    // (rule 1) needs field-level definite assignment threaded flow-sensitively,
    // exactly parallel to `assigned_` for locals: `assignedFields_` is the set
    // of §7.9-strict fields definitely assigned on every path reaching the
    // current point; `fieldsNeedingInit_` is the (declaration-ordered) list of
    // §7.9-strict fields the class must explicitly initialize. A synchronous
    // observation of `this` is admitted only where fieldsNeedingInit_ ⊆
    // assignedFields_.
    bool ctorMode_ = false;
    // True while visiting the arguments of the `base(...)`/`this(...)` chaining
    // call, where no field is assigned yet — any observation of `this` there is
    // an error (§22.7 rule 1, chaining position).
    bool inChainingPosition_ = false;
    // The declaring class is `sealed` and not `abstract` — the sole exemption
    // to §22.7 rule 2 (virtual dispatch from a constructor body).
    bool classSealedNonAbstract_ = false;
    std::vector<std::string_view> fieldsNeedingInit_;
    // fix #4699 (§9.9, v0.307, proposal 0107): the subset of
    // `fieldsNeedingInit_` whose TYPE is a constructor-only record. The
    // §7.9 diagnostic itself is generic — "constructor does not initialize
    // non-nullable field" — and the constructor-only reason is invisible
    // without this tag. Populated by the same sites that push to
    // `fieldsNeedingInit_`; consulted by `checkCtorFieldCompletion` to
    // append "(constructor-only record §9.9, has no well-defined default
    // value)" so the §9.9 property the rule names reaches the diagnostic.
    std::unordered_set<std::string_view> constructorOnlyTypedFields_;
    std::unordered_set<std::string_view> assignedFields_;

    // fix #2187 / §22.8 (single-assignment of readonly fields). Active while
    // walking ANY class constructor body — instance (runConstructor) or static
    // (runStaticConstructor). §22.8: "A field declared `readonly` may be
    // assigned only in a field initializer or in a constructor body" — and,
    // referenced by §7.4/§21.1 as "§22.8's single-assignment rule" /
    // "member-level runtime single-assignment", a readonly field is assigned
    // *exactly once*. The compiler previously enforced only the PLACEMENT
    // (checkReadonlyAssignment in ExprTypecheck.cpp accepts any assignment while
    // `inConstructor_`), not the once-ness — so `_f := a; _f := b;` compiled,
    // breaking the §7.4 readonly-field narrowing (#2116) whose ambient-fact
    // ride-into-a-closure is sound EXACTLY because an observed non-null readonly
    // value is final. A double assignment made a stored lambda deref a value the
    // ctor later nulled (probe-confirmed SEGV in `lam$0`).
    //
    // `readonlyMaybeAssigned_` is the set of readonly fields possibly assigned
    // on some path reaching the current point — the DUAL of `assignedFields_`
    // (which is the all-paths definite set): union at joins (joinUnionLive),
    // seeded at body entry with readonly fields that carry a field initializer
    // (they run as step 2 before a non-chaining ctor's body, §22.8). An
    // assignment to a readonly field already in this set is a second assignment
    // → error. `inLoopDepth_ > 0` marks an assignment textually inside a loop
    // body: a loop could assign the field on more than one iteration, and the
    // construction window carves out §7.4 narrowing so the compiler cannot prove
    // a guard limits it to once — so any readonly assignment inside a loop is
    // rejected (the conservative, sound reading of single-assignment).
    bool roCtorMode_ = false;
    int inLoopDepth_ = 0;
    std::unordered_set<std::string_view> readonlyMaybeAssigned_;

    // fix #4001 / §7.9: record-constructor field-completion tracking. Active
    // only while walking a record's instance constructor body
    // (runRecordConstructor). Deliberately SEPARATE from `ctorMode_` rather
    // than reusing it: `ctorMode_` also drives the §22.7 this-observation
    // gate (gateObservation/gateChainPositionFieldRead/visitCtorCall/
    // visitCtorMemberAccess), which is genuinely class-specific machinery
    // guarding a base-first-construction/virtual-dispatch footgun records do
    // not have (checkMember's comment on the record ctor branch). This flag
    // reuses ONLY the two class-agnostic parts of that machinery — marking a
    // `this.f := v`/bare `f := v` store toward `assignedFields_`, and the
    // §7.9 fall-off completeness check (checkCtorFieldCompletion) — so a
    // record body field/auto-property gets the SAME "every non-nullable
    // field must be assigned by every constructor" guarantee §7.9 states
    // generically (confirmed at spec line ~1452: a record constructor's
    // stores are "governed by §22.8's once-only and §7.9's definite-
    // assignment machinery"), without importing any observation-gate
    // rejection a record never needed.
    bool recordCtorMode_ = false;

    // fix #4015 / §7.9: static-constructor field-completion tracking. Active
    // only while walking a static constructor body (runStaticConstructor),
    // for both a class's and a record's static constructor. Reuses the same
    // two class-agnostic mechanisms `recordCtorMode_` reuses (see its own
    // comment above) — marking toward `assignedFields_` and the
    // checkCtorFieldCompletion fall-off check — for the identical reason:
    // there is no `this` in a static constructor, so none of the §22.7
    // this-observation gating (`ctorMode_`-gated) applies, but §7.9's
    // generic field-completion obligation ("assignment ... in the static
    // constructor, for static fields") applies exactly as for the instance
    // case.
    bool staticCtorMode_ = false;
    // fix #4029 / §7.9: the enclosing type's OWN declaration, set for the
    // duration of runStaticConstructor. §2.7 documents "the enclosing type's
    // name" (`TypeName.X`) as a legitimate, spec-named way to reach a static
    // member — not merely a fallback spelling — so the marking this drives
    // (isOwnStaticMemberTarget) resolves the assignment target by SYMBOL,
    // then checks the resolved member's declaring type against this pointer,
    // rather than pattern-matching the target expression's AST shape (which
    // cannot enumerate every legal spelling, `TypeName.X` included — the
    // false reject issue #4029 measured). The identity check is not optional:
    // `OtherType.Shared := v;` inside THIS type's static constructor must NOT
    // be mistaken for assigning to THIS type's own `Shared`, and unlike
    // `checkReadonlyOnceness`'s already-placement-restricted readonly-only
    // targets, a §7.9 completion-tracked static field need not be `readonly`
    // — nothing upstream restricts a mutable static field's writer to being
    // "this type's own code", so a same-named field on a different type is a
    // real, not merely theoretical, collision to guard against.
    const ast::TypeDecl* staticCtorType_ = nullptr;

    // §22.4 (v0.181): short-circuit-sensitive definite-assignment state for a
    // boolean sub-expression. `afterTrue` / `afterFalse` are the sets of
    // definitely-assigned names on the paths where the expression evaluated to
    // `true` and to `false` respectively. They differ exactly where a
    // short-circuit operator skips a call: `A and Call(out var x)` assigns `x`
    // only on the true continuation; `A or Call(out var x)` only on the false
    // continuation.
    struct CondState {
        DaSet afterTrue;
        DaSet afterFalse;
    };

    // Set intersection helper (a local is definitely assigned only where it is
    // assigned on *every* incoming path).
    static DaSet intersectSets(const DaSet& a, const DaSet& b) {
        DaSet r;
        for (auto n : a)
            if (b.count(n)) r.insert(n);
        return r;
    }

    // §22.4 (v0.181): whether an inline `out var` recipient must be tracked
    // path-sensitively for definite assignment. Only a non-nullable
    // reference-typed inline out var is unsafe to read on a path where the
    // introducing call never ran; value-typed and nullable inline out vars are
    // default-initialized (§7.9) and readable everywhere they are in scope, so
    // they are left untracked. The decision is recorded on the LocalSymbol at
    // type-check time (from the DECLARED out-param type, before its nullability
    // was stripped), because `declType` alone can no longer distinguish a
    // declared `T?` reference out var from a `T` one.
    bool inlineOutVarNeedsDA(const ast::IdentifierExpr& id) const {
        auto* loc = dynamic_cast<const LocalSymbol*>(ctx_.exprSymbol(id));
        return loc && loc->outVarNeedsDefiniteAssignment;
    }

    // §22.4 (v0.181): evaluate `e` for its effect on `assigned_` with
    // short-circuit precision, returning the definitely-assigned sets on its
    // true and false continuations. Reads inside `e` are diagnosed in place; an
    // inline `out var` assignment inside a short-circuited operand lands only on
    // the branch where the introducing call actually ran. On return `assigned_`
    // is left at the intersection of the two branch sets — the state that holds
    // regardless of `e`'s value, correct for using `e` as a plain
    // sub-expression or statement.
    CondState evalCond(const ast::Expr& e) {
        if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
            if (be->op == "and") {
                CondState a = be->left ? evalCond(*be->left)
                                       : CondState{assigned_, assigned_};
                // The right operand is evaluated only when the left is true.
                assigned_ = a.afterTrue;
                CondState b = be->right ? evalCond(*be->right)
                                        : CondState{assigned_, assigned_};
                CondState r;
                r.afterTrue = b.afterTrue;  // whole is true ⇒ both ran and true
                r.afterFalse =
                    intersectSets(a.afterFalse, b.afterFalse);  // either false
                assigned_ = intersectSets(r.afterTrue, r.afterFalse);
                return r;
            }
            if (be->op == "or") {
                CondState a = be->left ? evalCond(*be->left)
                                       : CondState{assigned_, assigned_};
                // The right operand is evaluated only when the left is false.
                assigned_ = a.afterFalse;
                CondState b = be->right ? evalCond(*be->right)
                                        : CondState{assigned_, assigned_};
                CondState r;
                r.afterTrue =
                    intersectSets(a.afterTrue, b.afterTrue);  // either true
                r.afterFalse = b.afterFalse;  // whole is false ⇒ both ran, false
                assigned_ = intersectSets(r.afterTrue, r.afterFalse);
                return r;
            }
        }
        if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e)) {
            if (ue->op == "not") {
                CondState a = ue->operand ? evalCond(*ue->operand)
                                          : CondState{assigned_, assigned_};
                // `not` swaps the two continuations; their intersection
                // (`assigned_`) is unchanged.
                return CondState{a.afterFalse, a.afterTrue};
            }
        }
        // Leaf / non-short-circuit expression: it evaluates unconditionally, so
        // its assignments and reads apply on both continuations.
        visitExpr(e);
        return CondState{assigned_, assigned_};
    }

    // §7.5 / §22.3 / §22.4 (v0.235, #2345): per-path definite-assignment
    // treatment for a null-conditional call `recv?.M(args)`, mirroring
    // evalCond's and/or short-circuit modeling. §7.5: "if any segment of a
    // chain is null, the remainder is not evaluated" — so when `recv` is
    // null, `M`'s argument list (and any `out` assignment it would produce)
    // never runs, exactly parallel to `and`'s unevaluated right operand when
    // the left is false. `afterFalse` is therefore the state where the
    // receiver was null and nothing beyond it evaluated; `afterTrue` is the
    // state where the receiver was non-null and the call's arguments ran.
    // The receiver expression `ncm.target` itself is evaluated
    // unconditionally (only the member access and the call's arguments are
    // the "remainder" §7.5 skips) — and if `ncm.target` is itself a further
    // null-conditional node (a chained `a?.b?.c(...)`), visitExpr recurses
    // into this same machinery for it, self-contained: it merges its own
    // split to the safe/conservative intersection before returning here, so
    // a nested `?.`-call's own out-var hazard is independently protected at
    // ITS OWN call site (see the chained-access self-pass test). The general
    // visitExpr entry point (below) merges the returned CondState to the
    // conservative intersection for ordinary (non-short-circuit-composed)
    // use — exactly as evalCond's and/or callers do.
    CondState evalNullCondCallArgs(const ast::CallExpr& ce,
                                   const ast::NullCondMemberExpr& ncm) {
        if (ncm.target) visitExpr(*ncm.target);
        // afterFalse: receiver null — the args (and any inline `out var`
        // declaration among them) are never evaluated.
        auto afterSkip = assigned_;
        // afterTrue: receiver non-null — the call's arguments run exactly as
        // an ordinary call's (existing visitCallArg semantics, unchanged).
        for (const auto& a : ce.args) visitCallArg(a);
        CondState r{/*afterTrue=*/assigned_, /*afterFalse=*/afterSkip};
        assigned_ = intersectSets(r.afterTrue, r.afterFalse);
        return r;
    }

    // True when `e` is a short-circuit boolean operator whose operands must be
    // evaluated path-sensitively (§22.4).
    static bool isShortCircuitExpr(const ast::Expr& e) {
        if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e))
            return be->op == "and" || be->op == "or";
        if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e))
            return ue->op == "not";
        return false;
    }

    // §29.11 / #1226: true when `e`'s resolved type is the lazy LINQ
    // sentinel (Named TypeRef, no declaration, no astNode, no importedName,
    // at least one genericArg).  Must match isLazyEnumerableType() in codegen.
    bool isLazyEnumerableExprType(const ast::Expr& e) const {
        const TypeRef* ty = ctx_.exprType(e);
        return ty && ty->kind == TypeRef::Kind::Named && !ty->declaration &&
               !ty->astNode && !ty->genericArgs.empty() && ty->importedName.empty();
    }

    // §29.11 / #1353: mark a bound lazy local as consumed (or report a
    // compile error if it was already consumed). `context` briefly describes
    // the consumption point for the diagnostic ("enumeration", "LINQ chain",
    // "IEnumerable<T> argument"). per §29.11 v0.165
    //
    // fix #8787: also the single-consumption iterables of `singleUseIterables_`
    // (§29.8 v0.359), whose diagnostic names §29.8's own remedies.
    void markLazyConsumed(const ast::IdentifierExpr& id,
                          const char* context) {
        const ast::Node* decl = localDeclNode(ctx_, id);
        DaKey k = declKey(decl, id.name);
        if (!consumedLazy_.count(k)) {
            consumedLazy_.insert(k);
            return;
        }
        auto it = decl ? singleUseIterables_.find(decl)
                       : singleUseIterables_.end();
        if (it != singleUseIterables_.end()) {
            ctx_.diagnostics().report(
                Severity::Error, id.span.begin,
                std::string("iterable `") + std::string(id.name) +
                "` was already consumed — `" + std::string(it->second) +
                "` declares an `owned` parameter, so the iterable it "
                "returns is single-consumption (§29.8, §29.11); at a value "
                "element type materialise it first (`.ToArray()`), or take "
                "the resource as a plain (borrowing) parameter, which keeps "
                "the iterable re-iterable (consumed again via " +
                context + ")");
            return;
        }
        ctx_.diagnostics().report(
            Severity::Error, id.span.begin,
            std::string("bound lazy query `") + std::string(id.name) +
            "` was already consumed — a lazy LINQ pipeline is "
            "single-consumption (§29.11); use `.ToArray()` to "
            "materialise it for multiple uses (consumed again via " +
            context + ")");
    }

    // fix #8787 (§29.8 / §29.11, v0.359): is `id` a local bound to a
    // single-consumption iterable (see `singleUseIterables_`)?
    bool isSingleUseIterableLocal(const ast::IdentifierExpr& id) const {
        const ast::Node* decl = localDeclNode(ctx_, id);
        return decl && singleUseIterables_.count(decl);
    }

    // fix #8787 (§29.8 / §29.11, v0.359): when `init` is a direct call to an
    // iterator method that declares an `owned` parameter and returns an
    // iterator-format ENUMERABLE head, the method's name; otherwise empty.
    // §29.8: "an iterable produced by an iterator method that declares an
    // `owned` or move-only parameter ... is single-consumption". The single-use
    // ENUMERATOR heads are excluded — there "the call's result is that
    // enumerator, and nothing further is needed". Not tracked statically here:
    // a cross-module iterator (no body to classify as an iterator) and the
    // move-only-parameter arm; the run-time claim in the iterator's
    // GetEnumerator (`emitIteratorMethod`) guards those.
    std::string_view singleUseIteratorCallee(const ast::Expr& init) const {
        auto* ce = dynamic_cast<const ast::CallExpr*>(&init);
        if (!ce || !ce->callee) return {};
        auto* ms = dynamic_cast<MethodSymbol*>(ctx_.exprSymbol(*ce->callee));
        if (!ms) return {};
        bool hasOwnedParam = false;
        for (Symbol* p : ms->params) {
            auto* ps = dynamic_cast<ParameterSymbol*>(p);
            if (ps && ps->modifier == "owned") {
                hasOwnedParam = true;
                break;
            }
        }
        if (!hasOwnedParam) return {};
        // An imported iterator is not tracked statically: its body is not
        // here, and its own compiled GetEnumerator still raises at run time.
        if (ctx_.isImported(ms)) return {};
        // SEAM-ACCESSOR: the method BODY is read (is it an iterator?), which no
        // symbol carries; an imported method was refused on the line above.
        auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
        if (!md || md->bodyKind != ast::MethodBodyKind::Block ||
            !md->returnType || !stmtsContainYield(md->stmts))
            return {};
        const TypeRef* rt = ctx_.resolvedType(*md->returnType);
        if (!rt || !common::isIterFormatEnumerableHead(rt->headName()))
            return {};
        return md->name;
    }

    void visitStmt(const ast::Stmt& s) {
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
            if (ld->initializer) visitExpr(*ld->initializer);
            if (!ld->name.empty()) {
                // fix #5335 (§7.9 / §21.1 / §21.6, v0.313): key this
                // declaration by the AST node that introduces it, NOT by its
                // name. Two `var t` in nested blocks are two different
                // variables (§21.6: a block local is visible only until the
                // matching `end`), so the inner one's initializer must not
                // mark the outer one assigned — the read of the outer `t`
                // after the block is still a §7.9 error. Sema anchors this
                // declaration's LocalSymbol on `ld` itself
                // (ExprTypecheck.cpp:18519 `lsym->decl = ld`), and resolves
                // every read/write of it back to that same node, so the
                // declaration and use sites agree on the key.
                DaKey k = declKey(ld, ld->name);
                declared_.insert(k);
                if (ld->initializer) {
                    assigned_.insert(k);
                    // fix #8787 (§29.8, v0.359): a binding of the iterable an
                    // `owned`-parameter iterator mints carries an enumeration
                    // right spent at §29.11's consumption points.
                    std::string_view mname =
                        singleUseIteratorCallee(*ld->initializer);
                    if (!mname.empty()) singleUseIterables_[ld] = mname;
                } else if (ld->type) {
                    // §7.9 (v0.299, #4419): a local of DEFAULTABLE type
                    // (§17.11 "defaultable" glossary entry) declared without an
                    // initializer holds that type's default from its
                    // declaration and may be read — `int`→0, `bool`→false,
                    // `char`→'\0', nullable types→null, records with all
                    // defaultable fields→all-fields-default, inline arrays of
                    // defaultable elements→per-slot default, the unit `()`→`()`.
                    // A non-defaultable type (a non-nullable reference type
                    // like `string`/`Object`/a class, a choice, a record or
                    // inline array with a non-defaultable component) still
                    // requires explicit assignment before read.
                    //
                    // Replaces the previous InlineArray-only carve-out, which
                    // silently admitted `var a: [3]NonDefaultable;` (non-
                    // defaultable element slots left as garbage) and over-
                    // rejected every other defaultable type — including `int`
                    // and `string?`, both admitted by the v0.298/§7.9 prose.
                    // `typeHasNoDefault` recurses into inline-array element
                    // types, so `[N]T` is admitted iff `T` is defaultable.
                    if (auto* rt = ctx_.resolvedType(*ld->type)) {
                        if (!typeHasNoDefault(rt, ctx_))
                            assigned_.insert(k);
                    }
                }
            }
            return;
        }
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            if (lc->value) visitExpr(*lc->value);
            if (!lc->name.empty()) {
                // fix #5335: keyed by the introducing node, as in the
                // LocalDecl arm above — a block-local `const` shadows an
                // outer same-named local rather than assigning it
                // (§21.1 / §21.6, v0.313).
                DaKey k = declKey(lc, lc->name);
                declared_.insert(k);
                assigned_.insert(k);  // const requires initializer
            }
            return;
        }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            // RHS first — that's a read before the write.
            if (as->value) visitExpr(*as->value);
            // fix #2187 / §22.8: single-assignment of a readonly field. Runs for
            // EVERY assignment op (`:=`, `??=`, compound) — any second write
            // breaks the finality the §7.4 narrowing (#2116) relies on. Placed
            // before the §22.7 field-DA bookkeeping below so it fires regardless
            // of whether the target is §7.9-strict (a nullable readonly field —
            // the exploit's `_f: string?` — is not, yet still narrows).
            //
            // fix #4673 (stdlib §6.5, §24; spec §22.8, v0.307): for `+=`/`-=`
            // on a field typed EventSource<T>/AsyncEventSource<T>/SharedEventSource<T>,
            // the compound form desugars to `.Add(h)`/`.Remove(h)` (§17.2) — it
            // neither reads nor writes the field's value, so §22.8's single-
            // assignment rule does not apply. Skip the onceness check for these
            // compound forms; ExprTC::checkEventSubscriptionHandler validates the
            // handler in the normal way.
            bool isEventSourceCompoundAssign = false;
            if (roCtorMode_ && as->target &&
                (as->op == "+=" || as->op == "-=")) {
                if (auto* fs = dynamic_cast<FieldSymbol*>(
                        ctx_.exprSymbol(*as->target))) {
                    if (TypeRef* fty = ctx_.exprType(*as->target)) {
                        if (fty->kind == TypeRef::Kind::Named &&
                            !fty->genericArgs.empty() &&
                            fty->genericArgs[0]) {
                            std::string_view hn = fty->headName();
                            if (hn == "EventSource" ||
                                hn == "AsyncEventSource" ||
                                hn == "SharedEventSource") {
                                isEventSourceCompoundAssign = true;
                            }
                        }
                    }
                }
            }
            if (roCtorMode_ && as->target && !isEventSourceCompoundAssign)
                checkReadonlyOnceness(*as->target, as->span.begin);
            // §22.7 rule 1 (v0.184): a `:=` store to a field or auto-property of
            // `this` marks that field definitely assigned toward the
            // observation gate, and is itself NOT an observation (do not recurse
            // into the `this` receiver). A computed-property `:=` target falls
            // through to visitExpr below, where its setter invocation is gated.
            // fix #4001 / §7.9: `recordCtorMode_` reuses this same bookkeeping
            // for a record constructor's own §7.9 obligation (see its
            // declaration) — feeding both the fall-off completeness check
            // AND, per fix #4014, `gateObservation`'s rule-1 gate, exactly as
            // it does for a class constructor. fix #4015 / #4029:
            // `staticCtorMode_` reuses the SAME completion-tracking machinery,
            // but through `isOwnStaticMemberTarget` — a DIFFERENT
            // (symbol-identity, not AST-shape) predicate, since a static
            // member's legal spellings include `TypeName.X` (§2.7), which no
            // AST-shape match on the target enumerates soundly (see that
            // function's own comment).
            if (staticCtorMode_ && as->op == ":=" && as->target) {
                std::string_view fname;
                if (isOwnStaticMemberTarget(*as->target, fname)) {
                    assignedFields_.insert(fname);
                    return;
                }
            } else if ((ctorMode_ || recordCtorMode_) && as->op == ":=" &&
                       as->target) {
                std::string_view fname;
                if (isThisFieldOrAutoPropTarget(*as->target, fname)) {
                    assignedFields_.insert(fname);
                    return;
                }
            }
            // Target as IdentifierExpr → local gets assigned. Other
            // targets (member/index) read their root path first.
            if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                    as->target.get())) {
                // fix #5335 (§7.9 / §21.1 / §21.6, v0.313): this WRITE must
                // mark the local sema resolved the target to — the one the
                // write actually names, per §2.7 rule 1's lexical resolution
                // — not "whatever local happens to share this name". Writing
                // to a block-local `t` that shadows an unassigned outer `t`
                // is an assignment of the INNER variable (§21.6), so the outer
                // one keeps its §7.9 obligation and the read after the block is
                // rejected. Falls back to the name key when sema resolved no
                // local (an `out` parameter, or an unresolved reference).
                DaKey k = declKey(localDeclNode(ctx_, *id), id->name);
                if (declared_.count(k)) {
                    assigned_.insert(k);
                }
                // fix #8787 (§29.8): a write to a single-consumption iterable
                // binding replaces the iterable, so its enumeration right is
                // fresh. Tracking continues only while the binding provably
                // holds such an iterable; any other value ends it (the
                // run-time claim stays the guard from there).
                if (const ast::Node* d = localDeclNode(ctx_, *id)) {
                    auto it = singleUseIterables_.find(d);
                    if (it != singleUseIterables_.end()) {
                        consumedLazy_.erase(k);
                        std::string_view mname =
                            as->value ? singleUseIteratorCallee(*as->value)
                                      : std::string_view{};
                        if (mname.empty()) singleUseIterables_.erase(it);
                        else it->second = mname;
                    }
                }
                // Bare ident that's NOT a declared local — could be a
                // field-on-this or a typo. Sema slice 3d's silent fall-
                // through covers the first case; here we don't flag.
            } else if (as->target) {
                visitExpr(*as->target);
            }
            return;
        }
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            if (es->expr) visitExpr(*es->expr);
            return;
        }
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            if (ds->value) visitExpr(*ds->value);
            return;
        }
        if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(&s)) {
            if (rs->value) visitExpr(*rs->value);
            // §22.3: every out-param must be assigned at each return.
            checkOutParams(&rs->span.begin);
            // §7.9 (Appendix C.1): an explicit `return` from a constructor is a
            // normal-exit path too, so every non-nullable field must already be
            // assigned on THIS path (a later assignment does not help a path
            // that returned before it). No-ops outside a constructor.
            checkCtorFieldCompletion(&rs->span.begin);
            terminated_ = true;
            return;
        }
        if (auto* tr = dynamic_cast<const ast::ThrowStmt*>(&s)) {
            if (tr->value) visitExpr(*tr->value);
            // A throw is an exit path; per §22.3 out-params need not be
            // assigned before a throw (the callee did not return normally).
            terminated_ = true;
            return;
        }
        if (auto* ifs = dynamic_cast<const ast::IfStmt*>(&s)) {
            // Each branch starts from the entry-assigned set; at join
            // the intersection becomes the new assigned set.
            // consumedLazy_ uses the same intersection semantics (#1226/§29.11):
            // a var is "definitely consumed" only when consumed on every path.
            //
            // §22.4 (v0.181): the guard is evaluated short-circuit-sensitively.
            // The `then` branch is reached only when the guard is TRUE, so it
            // starts from the guard's after-true set (an inline `out var` in an
            // `and`-conjunct is assigned there); each `elif` guard, the `else`
            // body, and the no-else fall-through are reached only when the
            // preceding guards were FALSE, so they thread the guard's after-false
            // set — the path on which a short-circuited call never ran.
            bool entryTerminated = terminated_;
            terminated_ = false;
            auto entryAssigned = assigned_;  // fix #1753 join fallback
            CondState c0 = ifs->ifBranch.condition
                               ? evalCond(*ifs->ifBranch.condition)
                               : CondState{assigned_, assigned_};
            auto consumedLazyEntry = consumedLazy_;
            // §22.7 (v0.184): field-assignment state is threaded in parallel to
            // `assigned_`. A guard expression assigns no field (assignments are
            // statements), so every branch body starts from the same entry
            // field-state; the post-`if` state is the intersection of the branch
            // field-outs (a field is assigned after the `if` only where assigned
            // on every reaching path). `fieldEntry` is that per-branch start.
            auto fieldEntry = assignedFields_;
            // fix #2187 / §22.8: readonly may-be-assigned state threaded in
            // parallel, with UNION at the join (joinUnionLive) — the dual of the
            // field-DA intersection. Each branch starts from the same entry set;
            // after the `if`, a readonly field is possibly-assigned if it was on
            // any live branch. `roEntry` is that per-branch start.
            auto roEntry = readonlyMaybeAssigned_;
            // `falseState` threads the assigned set on the path where every
            // guard checked so far was false.
            auto falseState = std::move(c0.afterFalse);
            assigned_ = std::move(c0.afterTrue);
            for (const auto& bs : ifs->ifBranch.body) {
                if (bs) visitStmt(*bs);
            }
            std::vector<DaSet> branchOuts;
            branchOuts.push_back(std::move(assigned_));
            std::vector<DaSet> consumedLazyOuts;
            consumedLazyOuts.push_back(std::move(consumedLazy_));
            std::vector<std::unordered_set<std::string_view>> fieldOuts;
            fieldOuts.push_back(std::move(assignedFields_));
            std::vector<std::unordered_set<std::string_view>> roOuts;
            roOuts.push_back(std::move(readonlyMaybeAssigned_));
            std::vector<bool> branchTerminated;
            branchTerminated.push_back(terminated_);
            for (const auto& el : ifs->elifBranches) {
                assigned_ = falseState;
                consumedLazy_ = consumedLazyEntry;
                assignedFields_ = fieldEntry;
                readonlyMaybeAssigned_ = roEntry;
                terminated_ = false;
                CondState ci = el.condition
                                   ? evalCond(*el.condition)
                                   : CondState{assigned_, assigned_};
                falseState = std::move(ci.afterFalse);
                assigned_ = std::move(ci.afterTrue);
                for (const auto& bs : el.body) {
                    if (bs) visitStmt(*bs);
                }
                branchOuts.push_back(std::move(assigned_));
                consumedLazyOuts.push_back(std::move(consumedLazy_));
                fieldOuts.push_back(std::move(assignedFields_));
                roOuts.push_back(std::move(readonlyMaybeAssigned_));
                branchTerminated.push_back(terminated_);
            }
            if (ifs->hasElse) {
                assigned_ = falseState;
                consumedLazy_ = consumedLazyEntry;
                assignedFields_ = fieldEntry;
                readonlyMaybeAssigned_ = roEntry;
                terminated_ = false;
                for (const auto& bs : ifs->elseBody) {
                    if (bs) visitStmt(*bs);
                }
                branchOuts.push_back(std::move(assigned_));
                consumedLazyOuts.push_back(std::move(consumedLazy_));
                fieldOuts.push_back(std::move(assignedFields_));
                roOuts.push_back(std::move(readonlyMaybeAssigned_));
                branchTerminated.push_back(terminated_);
            } else {
                branchOuts.push_back(std::move(falseState)); // no-else: guard-false path
                consumedLazyOuts.push_back(consumedLazyEntry); // no-else: no new consumption
                fieldOuts.push_back(fieldEntry); // no-else: guard-false path assigns no field
                roOuts.push_back(roEntry); // no-else: guard-false path assigns no readonly field
                branchTerminated.push_back(false);     // no-else = path live
            }
            // Intersect assigned / field sets over the LIVE branches only —
            // a branch that provably diverges (throw/return) reaches no join
            // and must not shrink the intersection (fix #1753, §17.x/§22.7).
            assigned_ =
                joinLiveBranches(branchOuts, branchTerminated, entryAssigned);
            // Intersect field-assignment sets (§22.7), same live-branch join.
            assignedFields_ =
                joinLiveBranches(fieldOuts, branchTerminated, fieldEntry);
            // fix #2187 / §22.8: UNION the readonly may-be-assigned sets over the
            // live branches — the dual of the intersection above.
            readonlyMaybeAssigned_ =
                joinUnionLive(roOuts, branchTerminated, roEntry);
            // Intersect consumedLazy_ sets (#1226). Kept as a whole-branch
            // intersection: lazy single-consumption (#1226) is a distinct
            // obligation from definite-assignment and out of this fix's scope.
            auto consumedOut = consumedLazyOuts.front();
            for (std::size_t i = 1; i < consumedLazyOuts.size(); ++i) {
                DaSet tmp;
                for (auto n : consumedOut) {
                    if (consumedLazyOuts[i].count(n)) tmp.insert(n);
                }
                consumedOut = std::move(tmp);
            }
            consumedLazy_ = std::move(consumedOut);
            // Post-if path is terminated only if all branches terminated.
            bool allTerminated = true;
            for (bool t : branchTerminated) {
                if (!t) { allTerminated = false; break; }
            }
            terminated_ = entryTerminated || allTerminated;
            return;
        }
        if (auto* ws = dynamic_cast<const ast::WhileStmt*>(&s)) {
            // §22.4 (v0.181): the guard is evaluated short-circuit-sensitively
            // and at least once. The body runs only when the guard is TRUE, so
            // it starts from the guard's after-true set (an inline `out var` in
            // an `and`-conjunct is assigned there). A `while` exits with its
            // guard FALSE (or ran zero times), so the post-loop state is the
            // guard's after-false set. Body-internal assignments do not survive
            // (the loop may run zero times), so they are not propagated past.
            // consumedLazy_ (#1226) is likewise restored to its post-guard
            // state: a zero-trip loop consumes nothing inside the body.
            bool entryTerminated = terminated_;
            terminated_ = false;
            CondState c = ws->condition ? evalCond(*ws->condition)
                                        : CondState{assigned_, assigned_};
            auto consumedLazyEntry = consumedLazy_;
            assigned_ = std::move(c.afterTrue);
            // §22.7 (v0.184): a zero-trip loop assigns no field, so body field
            // assignments do not survive past the loop (an observation after the
            // loop cannot assume the body ran). Observations *inside* the body
            // still see the body's growing field-state (a single iteration).
            auto fieldEntry = assignedFields_;
            // fix #2187 / §22.8: any assignment to a readonly field inside a loop
            // body could recur on a later iteration — rejected by checkReadonly
            // Onceness while `inLoopDepth_ > 0`. The body's rejected assignments
            // never enter `readonlyMaybeAssigned_`, and a zero-trip loop assigns
            // nothing, so the set is restored to entry after the loop.
            auto roEntry = readonlyMaybeAssigned_;
            ++inLoopDepth_;
            for (const auto& bs : ws->body) {
                if (bs) visitStmt(*bs);
            }
            --inLoopDepth_;
            assigned_ = std::move(c.afterFalse);
            consumedLazy_ = std::move(consumedLazyEntry);
            assignedFields_ = std::move(fieldEntry);
            readonlyMaybeAssigned_ = std::move(roEntry);
            terminated_ = entryTerminated; // loop may not execute
            return;
        }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
            // #1226 / §29.11: check and mark lazy-enumerable iterable as
            // consumed.  A second for-in over the same bound lazy local is
            // a compile error (the runtime would raise InvalidOperationException
            // — the static check surfaces it earlier with a better message).
            if (fs->iterable) {
                if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                        fs->iterable.get())) {
                    if (isLazyEnumerableExprType(*fs->iterable) ||
                        isSingleUseIterableLocal(*id)) {
                        // §29.11 point 1: enumeration (for-in) consumes the
                        // bound lazy. Use markLazyConsumed for consistency.
                        // fix #8787: and a §29.8 single-consumption iterable.
                        markLazyConsumed(*id, "for-in enumeration");
                    }
                }
                visitExpr(*fs->iterable);
            }
            if (fs->withExpr) visitExpr(*fs->withExpr);
            auto entry = assigned_;
            // Save consumedLazy_ AFTER marking the iterable (so the iterable
            // mark persists after the loop) but BEFORE entering the body (so
            // body-internal lazy consumptions are rolled back conservatively —
            // a body that runs 0 times does not consume any inner lazy vars).
            auto consumedLazyEntry = consumedLazy_;
            // §22.7 (v0.184): like `while`, a zero-trip `for` body assigns no
            // field, so body field assignments do not survive past the loop.
            auto fieldEntry = assignedFields_;
            // fix #2187 / §22.8: as with `while`, a readonly assignment in a
            // `for` body is rejected (loop iteration ⇒ potential re-assignment)
            // and the may-be-assigned set is restored past the zero-trip loop.
            auto roEntry = readonlyMaybeAssigned_;
            bool entryTerminated = terminated_;
            terminated_ = false;
            if (!fs->varName.empty()) {
                // fix #5335: the loop variable is anchored on the ForStmt
                // itself (ExprTypecheck.cpp:21943 `lsym->decl = fs`), so key
                // it by that node — a `for var i` that shadows an outer `i`
                // is a different variable (§21.1 / §21.6, v0.313).
                DaKey k = declKey(fs, fs->varName);
                declared_.insert(k);
                assigned_.insert(k);
            }
            ++inLoopDepth_;
            for (const auto& bs : fs->body) {
                if (bs) visitStmt(*bs);
            }
            --inLoopDepth_;
            assigned_ = std::move(entry);
            consumedLazy_ = std::move(consumedLazyEntry); // body-marks removed
            assignedFields_ = std::move(fieldEntry);
            readonlyMaybeAssigned_ = std::move(roEntry);
            terminated_ = entryTerminated; // loop may not execute
            return;
        }
        if (auto* dob = dynamic_cast<const ast::DoEndBlock*>(&s)) {
            // `do ... end` is a single straight-line block; terminated_
            // propagates naturally (a throw/return inside terminates the path).
            for (const auto& bs : dob->body) {
                if (bs) visitStmt(*bs);
            }
            return;
        }
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(&s)) {
            auto entry = assigned_;
            auto consumedLazyEntry = consumedLazy_;
            // §22.7 (v0.184): the try-body may abort at any point (before a
            // field assignment completes), and each catch arm starts from the
            // entry field-state; a field is assigned after the `try` only where
            // assigned on every arm (the try-body-completed path and every
            // catch path). `fieldEntry` is that per-arm start.
            auto fieldEntry = assignedFields_;
            auto roEntry = readonlyMaybeAssigned_;
            bool entryTerminated = terminated_;
            terminated_ = false;
            for (const auto& bs : ts->body) {
                if (bs) visitStmt(*bs);
            }
            // Try-body may abort at any point → join with entry for
            // the post-try set; catch arms each start from entry.
            std::vector<DaSet> outs;
            outs.push_back(std::move(assigned_));
            std::vector<DaSet> consumedLazyOuts;
            consumedLazyOuts.push_back(std::move(consumedLazy_));
            std::vector<std::unordered_set<std::string_view>> fieldOuts;
            fieldOuts.push_back(std::move(assignedFields_));
            // fix #2187 / §22.8: the readonly may-be-assigned state after the try
            // BODY — a throw could occur after any try-body readonly assignment
            // completed, so each catch arm starts seeing those possible
            // assignments (over-approx: reset to `roTryBody`, NOT the pre-try
            // `roEntry`). This makes `try _f:=a; catch _f:=b; end;` a rejected
            // double-assign (one throw edge leaves `_f` already set), while two
            // mutually-exclusive catch arms each assigning `_f` stay accepted
            // (each resets to the same `roTryBody`, not accumulating).
            auto roTryBody = readonlyMaybeAssigned_;
            std::vector<std::unordered_set<std::string_view>> roOuts;
            roOuts.push_back(std::move(readonlyMaybeAssigned_));
            std::vector<bool> armTerminated;
            armTerminated.push_back(terminated_);
            for (const auto& arm : ts->catches) {
                assigned_ = entry;
                consumedLazy_ = consumedLazyEntry;
                assignedFields_ = fieldEntry;
                readonlyMaybeAssigned_ = roTryBody;
                terminated_ = false;
                if (arm.body) visitStmt(*arm.body);
                outs.push_back(std::move(assigned_));
                consumedLazyOuts.push_back(std::move(consumedLazy_));
                fieldOuts.push_back(std::move(assignedFields_));
                roOuts.push_back(std::move(readonlyMaybeAssigned_));
                armTerminated.push_back(terminated_);
            }
            // Intersect assigned / field sets over the LIVE arms only — the
            // try-body-completed path or a catch arm that provably diverges
            // (throw/return) reaches no post-try join, so it must not shrink
            // the intersection (fix #1753, §17.x/§22.7).
            assigned_ = joinLiveBranches(outs, armTerminated, entry);
            // Intersect field-assignment sets (§22.7), same live-arm join.
            assignedFields_ =
                joinLiveBranches(fieldOuts, armTerminated, fieldEntry);
            // fix #2187 / §22.8: UNION the readonly may-be-assigned sets over the
            // live arms (dual of the field intersection). The finally body below
            // runs in this joined state — a readonly assignment there over a
            // try/catch-assigned field is a rejected double-assign.
            readonlyMaybeAssigned_ =
                joinUnionLive(roOuts, armTerminated, roTryBody);
            // Intersect consumedLazy_ sets (#1226). Kept as a whole-arm
            // intersection: lazy single-consumption is a distinct obligation
            // from definite-assignment, out of this fix's scope.
            auto consumedPost = consumedLazyOuts.front();
            for (std::size_t i = 1; i < consumedLazyOuts.size(); ++i) {
                DaSet tmp;
                for (auto n : consumedPost) {
                    if (consumedLazyOuts[i].count(n)) tmp.insert(n);
                }
                consumedPost = std::move(tmp);
            }
            consumedLazy_ = std::move(consumedPost);
            // Post-try path is terminated only if all arms terminated.
            bool allTerminated = true;
            for (bool t : armTerminated) {
                if (!t) { allTerminated = false; break; }
            }
            terminated_ = entryTerminated || allTerminated;
            for (const auto& bs : ts->finallyBody) {
                if (bs) visitStmt(*bs);
            }
            return;
        }
        if (auto* cs = dynamic_cast<const ast::CaseStmt*>(&s)) {
            // §19 / §22.3 / §22.7 (fix #1681, rebased onto #1679's field-DA):
            // a statement-position `case` is a branching construct exactly
            // like `if`/`try` above — each arm is a mutually exclusive path
            // from the pre-case state, joined afterward by intersecting the
            // assigned sets (local AND field, §22.7) over the LIVE arms
            // (fix #1753). This construct was previously entirely unvisited
            // here (no dynamic_cast branch existed), so every statement inside
            // a case arm — `return`s, `out`-param assignments, and
            // `this.f := ...` field assignments — was invisible to
            // definite-assignment: an exhaustively-assigning case body was
            // wrongly REJECTED (the fall-off / observation check fired since
            // no arm's assignment was ever recorded), and a `return` in one
            // arm that never assigned an `out` param (or a field before a
            // `this`-observation) was wrongly ACCEPTED whenever an assignment
            // before/after the case masked the gap.
            //
            // §19.6: a statement-position case with no provable catch-all arm
            // has an implicit "no match" path that "falls through with no
            // action" — a live branch carrying the entry state unchanged,
            // joined in below exactly like `if`'s no-else branch.
            if (cs->scrutinee) visitExpr(*cs->scrutinee);
            bool entryTerminated = terminated_;
            auto entryAssigned = assigned_;
            auto entryConsumedLazy = consumedLazy_;
            auto fieldEntry = assignedFields_;
            // fix #2187 / §22.8: readonly may-be-assigned entry — case arms are
            // mutually exclusive (like if/else), so each resets to `roEntry` and
            // the post-case set is the UNION over live arms (joinUnionLive).
            auto roEntry = readonlyMaybeAssigned_;
            std::vector<DaSet> armOuts;
            std::vector<DaSet> armConsumedLazyOuts;
            std::vector<std::unordered_set<std::string_view>> armFieldOuts;
            std::vector<std::unordered_set<std::string_view>> armRoOuts;
            std::vector<bool> armTerminated;
            bool hasCatchAll = false;
            for (const auto& arm : cs->arms) {
                assigned_ = entryAssigned;
                consumedLazy_ = entryConsumedLazy;
                assignedFields_ = fieldEntry;
                readonlyMaybeAssigned_ = roEntry;
                terminated_ = false;
                // Pattern bindings (`var t`) are non-destructive fresh names
                // (§19 pattern binding), always definitely assigned within the
                // arm by construction, so they are intentionally not added to
                // declared_/assigned_ here (a read simply passes checkRead's
                // declared_ gate silently, same as a field or outer local;
                // §19.3).
                if (arm.guard) visitExpr(*arm.guard);
                if (caseArmIsUnguardedCatchAll(arm)) hasCatchAll = true;
                if (arm.bodyKind == ast::CaseArmBodyKind::Expression) {
                    if (arm.exprBody) visitExpr(*arm.exprBody);
                } else {
                    for (const auto& bs : arm.stmts) {
                        if (bs) visitStmt(*bs);
                    }
                }
                armOuts.push_back(std::move(assigned_));
                armConsumedLazyOuts.push_back(std::move(consumedLazy_));
                armFieldOuts.push_back(std::move(assignedFields_));
                armRoOuts.push_back(std::move(readonlyMaybeAssigned_));
                armTerminated.push_back(terminated_);
            }
            if (!hasCatchAll) {
                // §19.6 implicit no-match fall-through: a live path that
                // assigns nothing — carries the entry state unchanged.
                armOuts.push_back(entryAssigned);
                armConsumedLazyOuts.push_back(entryConsumedLazy);
                armFieldOuts.push_back(fieldEntry);
                armRoOuts.push_back(roEntry);
                armTerminated.push_back(false);
            }
            // Join over the LIVE arms only (fix #1753): a `return`/`throw` arm
            // reaches no post-case join, so it must not shrink the local- or
            // field-DA intersection. consumedLazy_ stays a whole-arm
            // intersection (lazy single-consumption is out of DA scope).
            assigned_ = joinLiveBranches(armOuts, armTerminated, entryAssigned);
            assignedFields_ =
                joinLiveBranches(armFieldOuts, armTerminated, fieldEntry);
            // fix #2187 / §22.8: UNION the readonly may-be-assigned sets over the
            // live arms (dual of the field intersection).
            readonlyMaybeAssigned_ =
                joinUnionLive(armRoOuts, armTerminated, roEntry);
            if (!armConsumedLazyOuts.empty()) {
                auto consumedOut = armConsumedLazyOuts.front();
                for (std::size_t i = 1; i < armConsumedLazyOuts.size(); ++i) {
                    DaSet tmp;
                    for (auto n : consumedOut) {
                        if (armConsumedLazyOuts[i].count(n)) tmp.insert(n);
                    }
                    consumedOut = std::move(tmp);
                }
                consumedLazy_ = std::move(consumedOut);
            } else {
                consumedLazy_ = std::move(entryConsumedLazy);
            }
            bool allTerminated = true;
            for (bool t : armTerminated) {
                if (!t) { allTerminated = false; break; }
            }
            terminated_ = entryTerminated || allTerminated;
            return;
        }
        if (auto* is = dynamic_cast<const ast::IncrementStmt*>(&s)) {
            if (is->target) visitExpr(*is->target);
            // fix #2187 / §22.8: `_f++`/`_f--` on a readonly field is a
            // read-modify-WRITE — a second write over any prior assignment
            // breaks single-assignment exactly as a `:=` would.
            if (roCtorMode_ && is->target)
                checkReadonlyOnceness(*is->target, is->span.begin);
            return;
        }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
            if (ys->value) visitExpr(*ys->value);
            return;
        }
    }

    void visitExpr(const ast::Expr& e) {
        // §22.4 (v0.181): a short-circuit boolean operator evaluates its
        // operands path-sensitively. Route it through evalCond, which leaves
        // `assigned_` at the state that holds regardless of the operator's
        // value (the intersection of its true/false continuations) — so a
        // conditionally-assigned inline `out var` does not leak past the
        // operator as definitely assigned.
        if (isShortCircuitExpr(e)) {
            (void)evalCond(e);
            return;
        }
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
            // §22.7 rule 1 (v0.184): a bare `this` reached here is `this` used
            // as a value — an argument, a stored/returned reference, an
            // `is`/`is not`/`as` operand — i.e. a synchronous observation.
            // Receiver-`this` uses (`this.f`, `this.M(...)`) are intercepted by
            // the parent MemberAccess/Call handlers and never recurse into this
            // leaf. `base` alone is not a value (only `base.member`), so only
            // `this` is gated. per §22.7
            //
            // fix #4014: also gated under `recordCtorMode_` — a record's
            // constructor can pass `this` as an argument or store it before a
            // field is assigned exactly as a class's can (measured: doing so
            // reaches a SEPARATE, pre-existing codegen defect — malformed IR —
            // on the pre-fix compiler regardless of field-assignment order;
            // filed as its own issue since it is independent of definite
            // assignment). Rejecting here is strictly better than reaching
            // that crash uninitialized.
            if ((ctorMode_ || recordCtorMode_) && id->name == "this") {
                gateObservation(id->span.begin, "reference to `this`");
                return;
            }
            // fix #3583 (§22.8 step 0 / §22.10), widened by fix #3829
            // (§12.8 / §22.10): the bare spelling of a field, auto-property,
            // or primary-constructor parameter in the chaining position.
            gateChainPositionFieldRead(*id, id->span.begin);
            checkRead(*id);
            return;
        }
        // Recurse into children. We share this with the ownership
        // analyzer's shape but don't need its discharge logic.
        if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
            if (be->left) visitExpr(*be->left);
            if (be->right) visitExpr(*be->right);
            return;
        }
        if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e)) {
            if (ue->operand) visitExpr(*ue->operand);
            // §28.8.1 / §7.9 (v0.300, #4686): the bare in-scope spelling of an
            // `owned` field of the enclosing instance as the operand of a
            // `move` — `move _resource` is `move this._resource` per §28.8.1 —
            // is a definite-assignment violation when the field has not yet
            // been assigned on the reaching path. The case (s28_8_1_0009) is
            // a constructor whose only `owned` field has no initializer, so
            // the body's first statement is `var old := move _resource;` and
            // the field has no value to move. §7.9 / §28.8.1: "Inside a
            // constructor body, the field has no value to move until it has
            // been assigned; a `move x.f` before the field's first assignment
            // is a definite-assignment violation, the same rule as for any
            // other read of an unassigned non-nullable slot."
            //
            // The plain `visitExpr(operand)` above does not catch this:
            // checkRead (line ~2131) only flags unassigned locals, not
            // fields. Detect the bare-identifier-move pattern here and gate
            // on the ctor-mode field-assignment state. We deliberately do
            // NOT extend this to `this.f` member-access form — the case
            // corpus spells the bare identifier and the spec names that
            // form, and widening to member-access would require resolving
            // the receiver expression's `this` kind and confirming `f` is
            // an `owned` instance field of the enclosing type (a wider
            // change with more fallout risk on existing tests).
            if (ctorMode_ && ue->op == "move" && ue->operand) {
                if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                        ue->operand.get())) {
                    if (id->name != "this" && id->name != "base" &&
                        std::find(fieldsNeedingInit_.begin(),
                                  fieldsNeedingInit_.end(),
                                  id->name) != fieldsNeedingInit_.end() &&
                        !assignedFields_.count(id->name)) {
                        ctx_.diagnostics().report(
                            Severity::Error, ue->span.begin,
                            std::string("`move` of field `") +
                            std::string(id->name) +
                            "` before its first constructor assignment — "
                            "the field has no value to move until it is "
                            "assigned (definite-assignment rule, §7.9, "
                            "§28.8.1)");
                    }
                }
            }
            return;
        }
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
            // §22.7 (v0.184): `this.member`/`base.member` — a computed-property
            // read is an observation; a field/auto-property read is not.
            // Handled (and the `this`/`base` receiver not recursed into) here.
            if (visitCtorMemberAccess(*ma)) return;
            if (ma->target) visitExpr(*ma->target);
            return;
        }
        if (auto* nc = dynamic_cast<const ast::NullCondMemberExpr*>(&e)) {
            if (nc->target) visitExpr(*nc->target);
            return;
        }
        if (auto* ce = dynamic_cast<const ast::CallExpr*>(&e)) {
            // §22.7 rule 1/2 (v0.184): a receiver-`this` call (`this.M(...)`,
            // `base.M(...)`, or an implicit-`this` bare `M(...)`) is a
            // construction-time observation; handle it (and its args) here.
            if (visitCtorCall(*ce)) return;
            // §29.11 point 2 (#1353): applying a further deferred LINQ
            // operator to a bound lazy local consumes that local.  Detect
            // by: call result type is lazy-enumerable AND the callee is a
            // MemberAccessExpr whose receiver is a lazy-enumerable identifier.
            // Example: `var q2 := q.Select(f)` — q is consumed here.
            // per §29.11 v0.165
            if (isLazyEnumerableExprType(e)) {
                if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                        ce->callee.get())) {
                    if (ma->target) {
                        if (const auto* rid =
                                dynamic_cast<const ast::IdentifierExpr*>(
                                    ma->target.get())) {
                            // fix #8787: §29.8 "a further deferred
                            // operator" over a single-consumption iterable.
                            if (isLazyEnumerableExprType(*ma->target) ||
                                isSingleUseIterableLocal(*rid)) {
                                // Check DA assignment (read) first, then
                                // mark the bound lazy as consumed.
                                checkRead(*rid);
                                markLazyConsumed(*rid, "LINQ chain operator");
                                // Visit the call's own args (lambda/predicates)
                                // — but not the callee identifier again.
                                for (const auto& a : ce->args) {
                                    visitCallArg(a);
                                }
                                return;
                            }
                        }
                    }
                }
            }
            // §29.11 point 1 (#6197): a terminal operator (`Count`, `First`,
            // `ToArray`, `Sum`, …) applied to a bound lazy local spends its
            // enumeration right. Detect: call result is NOT lazy-enumerable
            // (a deferred operator is handled above) AND the callee is a member
            // access whose receiver is a lazy-enumerable identifier.
            // per §29.11 v0.338
            if (ctx_.exprType(e) && !isLazyEnumerableExprType(e)) {
                if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                        ce->callee.get())) {
                    // Only stdlib §5's IEnumerable operators consume; an Object
                    // member (ToString, GetHashCode, Equals, GetType) is not on
                    // §29.11's consumption list. (#6197 follow-up)
                    const bool isLinqMember =
                        common::isBuiltinCollectionLinqOperatorName(
                            ma->member) ||
                        common::isStringLinqOperatorMemberName(ma->member);
                    if (const auto* rid =
                            dynamic_cast<const ast::IdentifierExpr*>(
                                ma->target.get())) {
                        if (isLinqMember &&
                            isLazyEnumerableExprType(*ma->target)) {
                            checkRead(*rid);
                            markLazyConsumed(*rid, "terminal operator");
                            for (const auto& a : ce->args) visitCallArg(a);
                            return;
                        }
                        // fix #8787 (§29.8, v0.359): a single-consumption
                        // iterable's right is spent by "a terminal operator,
                        // a `GetEnumerator()` or `GetAsyncEnumerator()` call
                        // or its owning form".
                        if (isSingleUseIterableLocal(*rid) &&
                            (isLinqMember || ma->member == "GetEnumerator" ||
                             ma->member == "GetAsyncEnumerator" ||
                             ma->member == "GetOwningEnumerator" ||
                             ma->member == "GetOwningAsyncEnumerator")) {
                            checkRead(*rid);
                            const char* how =
                                isLinqMember ? "terminal operator"
                                : ma->member == "GetEnumerator"
                                    ? "GetEnumerator() call"
                                : ma->member == "GetAsyncEnumerator"
                                    ? "GetAsyncEnumerator() call"
                                : ma->member == "GetOwningEnumerator"
                                    ? "GetOwningEnumerator() call"
                                    : "GetOwningAsyncEnumerator() call";
                            markLazyConsumed(*rid, how);
                            for (const auto& a : ce->args) visitCallArg(a);
                            return;
                        }
                    }
                }
            }
            // §7.5 / §22.4 (v0.235, #2345): `recv?.M(args)` — the callee is a
            // NullCondMemberExpr. Give this the same per-path short-circuit
            // treatment evalCond already gives and/or (see
            // evalNullCondCallArgs): the args — and any `out` assignment
            // they produce — run only on the receiver-non-null continuation.
            // Previously this fell through to the generic handling below,
            // which visited the callee (a no-op read of the receiver chain)
            // and then walked every argument via visitCallArg UNCONDITIONALLY
            // — marking an inline `out var` recipient "assigned" on the
            // straight-line path regardless of whether the call was actually
            // reachable only conditionally (the gap #2345 tracks).
            if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                    ce->callee.get())) {
                (void)evalNullCondCallArgs(*ce, *ncm);
                return;
            }
            if (ce->callee) visitExpr(*ce->callee);
            for (const auto& a : ce->args) {
                visitCallArg(a);
            }
            return;
        }
        if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(&e)) {
            if (nc->callee) visitExpr(*nc->callee);
            for (const auto& a : nc->args) {
                visitCallArg(a);
            }
            return;
        }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
            if (ix->target) visitExpr(*ix->target);
            for (const auto& a : ix->indices) {
                if (a.value) visitExpr(*a.value);
            }
            return;
        }
        if (auto* bg = dynamic_cast<const ast::PostfixBangExpr*>(&e)) {
            if (bg->operand) visitExpr(*bg->operand);
            return;
        }
        if (auto* ne = dynamic_cast<const ast::NewExpr*>(&e)) {
            // §22.4 / §7.9 (v0.235, #2409): route each constructor argument
            // through visitCallArg, exactly as the CallExpr case below does
            // for a method call's arguments — an inline `out var`/`out owned
            // var` recipient of a constructor call is a pure WRITE (marks
            // `assigned_`, and — when `inlineOutVarNeedsDA` says the
            // recipient is a non-nullable reference type — `declared_`, so a
            // later read on a path where the `new` call did not run is
            // diagnosed), not a plain read of a not-yet-declared name. Before
            // this fix every constructor argument (including an `out var`
            // recipient's own declaring occurrence) fell through to a bare
            // `visitExpr`, whose IdentifierExpr leaf case is `checkRead` —
            // never `assigned_.insert`/`declared_.insert` — so a ctor
            // out-var's name was NEVER registered with this pass at all: a
            // later read on a short-circuit-skipped path (`flag and new
            // T(..., out var n).ok`) silently passed DA (n not in
            // `declared_`, so `checkRead` is a no-op) instead of being
            // rejected per §22.4's "a read of a non-nullable-reference-typed
            // out variable [on a path where the call may not have run] is a
            // compile error" — confirmed live as a SEGFAULT (garbage-pointer
            // comparison), not a diagnostic, before this fix. This mirrors
            // #2409's sema-registration fix (ExprTypecheck_Exprs.cpp's
            // NewExpr `out var` handling, which now sets
            // `outVarNeedsDefiniteAssignment`) — that fix alone left this gap
            // live, because `inlineOutVarNeedsDA` is only ever consulted from
            // inside `visitCallArg`, which the NewExpr case never called.
            for (const auto& a : ne->args) {
                visitCallArg(a);
            }
            return;
        }
        if (auto* cd = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
            if (cd->condition) visitExpr(*cd->condition);
            if (cd->thenValue) visitExpr(*cd->thenValue);
            if (cd->elseValue) visitExpr(*cd->elseValue);
            return;
        }
        // §17.15 (v0.216, #2098): the binding atom `(var x := E; body)` —
        // clauses evaluate first (each initializer is a read position), the
        // body last. A clause binding is definitely assigned by its own
        // clause (A.7 BindClause mandates the initializer), so no
        // declared-unassigned state ever arises for it; the walk exists so
        // reads of ENCLOSING unassigned locals inside the atom are still
        // diagnosed.
        if (auto* bx = dynamic_cast<const ast::BindExpr*>(&e)) {
            for (const auto& cl : bx->clauses)
                if (cl && cl->initializer) visitExpr(*cl->initializer);
            if (bx->body) visitExpr(*bx->body);
            return;
        }
        if (auto* te = dynamic_cast<const ast::TypeTestExpr*>(&e)) {
            if (te->operand) visitExpr(*te->operand);
            return;
        }
        if (auto* th = dynamic_cast<const ast::ThrowExpr*>(&e)) {
            if (th->operand) visitExpr(*th->operand);
            return;
        }
        if (auto* we = dynamic_cast<const ast::WithExpr*>(&e)) {
            if (we->source) visitExpr(*we->source);
            for (const auto& ia : we->assigns) {
                if (ia.value) visitExpr(*ia.value);
            }
            return;
        }
        if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(&e)) {
            // §22.3 (fix #2631): a lambda body is a CALLEE — it can declare
            // an `out` parameter (`(out int) -> ()` is a legal function type,
            // and `tests/codegen/ref_out_params_test.cpp:115-124` exercises the
            // shape), and §22.3 imposes the same callee-side assignment
            // obligation on it as on a method: every `out` parameter must be
            // assigned on every normal-completion (return) path, throw
            // exempt. Before this fix the walker skipped the node entirely
            // with the comment "we don't analyze it recursively here; that's
            // an exercise for a later slice (capture model and closure-DA are
            // non-trivial)". That comment is still right about *full*
            // closure-DA, but the `out`-parameter obligation is callee-local
            // — an `out` parameter of a lambda is not a captured variable, so
            // the check needs no capture analysis. Walking the lambda body
            // with a fresh MethodDA discharges the §22.3 obligation; the
            // wider closure-DA work is left as a follow-up.
            //
            // Narrow scope, matching #2595's narrow expression-body fix: a
            // lambda with NO `out` parameter is untouched — entering the
            // walk unconditionally would newly subject every lambda in the
            // language to the walker's other (§29.11 lazy-consumption,
            // local-DA read) bookkeeping for no §22.3 benefit.
            //
            // Both body forms matter: block (`isBlockBody` → `stmts`,
            // `do … end`) and expression (`!isBlockBody` → `exprBody`,
            // `=> E;`). A fresh MethodDA per lambda expression so each
            // lambda's `out`-parameter set and body are analyzed
            // independently — capturing semantics (the wider closure-DA
            // problem) are deliberately out of scope here.
            // fix #6721 (§9.4 / §22.7 rule 3, v0.340): "In a value kind's
            // constructor body the same copy is a whole-value read of `this`
            // under §22.7 rule 1" — a lambda here that names the receiver
            // copies it at formation, so rule 1 gates the formation.
            if (recordCtorMode_ && ctx_.ctorLambdaCapturesThis(*lam))
                gateObservation(lam->span.begin,
                                "a lambda capturing `this`, which copies the "
                                "receiver value at formation (§9.4)");
            if (hasOutParam(lam->params)) {
                MethodDA da(ctx_);
                if (lam->isBlockBody) {
                    da.run(lam->params, lam->stmts);
                } else if (lam->exprBody) {
                    da.runExpressionBody(lam->params, *lam->exprBody);
                }
            }
            return;
        }
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(&e)) {
            for (const auto& k : cl->keys) {
                if (k) visitExpr(*k);
            }
            for (const auto& v : cl->elements) {
                if (v) visitExpr(*v);
            }
            return;
        }
        if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(&e)) {
            // fix #8308 (§29.11, v0.357): a string-interpolation HOLE is an
            // ordinary expression position, and this walker is where §29.11's
            // single-consumption check lives: `visitExpr`'s CallExpr arm
            // spends the bound query's enumeration right at a terminal
            // operator / a further deferred operator (§29.11 consumption
            // points 1 and 2), and `visitCallArg` spends it when the query is
            // passed as an `IEnumerable<T>` argument (point 3). With the hole
            // not walked, a consumption INSIDE a hole was invisible: the
            // second consumption of the same query was not the located §29.11
            // rejection, the program compiled, and it raised
            // `InvalidOperationException` at run time instead — the loud
            // failure §29.11 reserves for a re-enumeration the flow analysis
            // CANNOT see.
            //
            // The hole is walked, so the consumption is counted where it is
            // written. The walk is the ordinary one, so a hole that reads an
            // unassigned local is now a §7.9 definite-assignment violation
            // too — the same reading the same expression outside a hole
            // gets, which is what "a hole is an ordinary expression position"
            // means.
            // // per §29.11
            for (const auto& part : is->parts) {
                if (part.expr) visitExpr(*part.expr);
            }
            return;
        }
        // Everything above either returned or is a genuinely childless leaf.
        // Anything ELSE reaching here is a composite form this walker has no
        // arm for and therefore cannot see into. As of v0.357 that is
        // `RangeExpr` (lo/hi/step) and `CaseExpr` (scrutinee, guards, arm
        // bodies) — each can contain a call, hence an `out` argument that
        // DISCHARGES the §22.3 obligation. (`InterpolatedStringExpr` (its
        // holes) left this list with fix #8308: a hole is an ordinary
        // expression position, and §29.11's single-consumption check lives in
        // this walker, so a consumption inside a hole had to be visible here.)
        //
        // Record it so `runExpressionBody` can decline to report rather than
        // emit a false reject (fix #2595 follow-up). Deliberately a leaf
        // WHITELIST rather than a blind-form blacklist: a newly added Expr node
        // then defaults to "unanalyzed" — a missed diagnosis, the safe
        // direction — instead of being silently mis-reported as unassigned.
        // Read only by `runExpressionBody`; the block-bodied path never
        // consults it, so this adds no behavior change there.
        if (!isChildlessLeaf(e)) sawUnanalyzedForm_ = true;
    }

    // True for the Expr forms that genuinely have no `Expr` child, so their
    // absence from visitExpr's chain loses nothing. `TypeOfExpr`/`NameOfExpr`/
    // `DefaultExpr` hold a `Type`/`QualifiedName`, not an expression;
    // `MarkedTransferExpr` holds only the transferred name (`owned x`).
    static bool isChildlessLeaf(const ast::Expr& e) {
        return dynamic_cast<const ast::IntLiteralExpr*>(&e) ||
               dynamic_cast<const ast::FloatLiteralExpr*>(&e) ||
               dynamic_cast<const ast::CharLiteralExpr*>(&e) ||
               dynamic_cast<const ast::StringLiteralExpr*>(&e) ||
               dynamic_cast<const ast::VerbatimStringExpr*>(&e) ||
               dynamic_cast<const ast::BoolLiteralExpr*>(&e) ||
               dynamic_cast<const ast::NullLiteralExpr*>(&e) ||
               dynamic_cast<const ast::TypeOfExpr*>(&e) ||
               dynamic_cast<const ast::NameOfExpr*>(&e) ||
               dynamic_cast<const ast::DefaultExpr*>(&e) ||
               dynamic_cast<const ast::UnitExpr*>(&e) ||
               dynamic_cast<const ast::MarkedTransferExpr*>(&e);
    }

    // §22.3 (#747 R43): an `out` argument is an OUTPUT location, not a read —
    // "the variable need not be initialized before the call", and the callee
    // assigns it on every exit path, so a bare local passed as `out x` is
    // DEFINITELY ASSIGNED after the call. Mark it assigned and do not treat it
    // as a read. (Previously every call argument was visited as a read, so a
    // pre-declared `var x: int; M(out x)` drew a false "read of unassigned"
    // both at the argument position and at every post-call read. The inline
    // `out var x` form was unaffected only because its name is not tracked in
    // declared_.) A `ref` argument, by contrast, IS a read (the variable must
    // be assigned before the call) and is visited normally. An `out` target
    // that is a member/index location (`out obj.f`, `out arr[i]`) still reads
    // its sub-expressions (the receiver and index), so only a bare identifier
    // target is treated as a pure write.
    void visitCallArg(const ast::CallArgument& a) {
        if (!a.value) return;
        // fix #2206 / §22.8: a `ref`/`out` argument whose operand resolves to a
        // readonly field is an assignment to that field — the callee writes
        // through the alias (`out` definitely, `ref` possibly; soundness assumes
        // it might). The once-check (#2187's checkReadonlyOnceness) previously
        // fired only on AssignmentStmt/IncrementStmt, so a readonly field
        // assigned by `:=` could be written a SECOND time through an `out`/`ref`
        // argument without diagnosis — the same finality break the §7.4/#2116
        // narrowing anchor is sound only against (an observed non-null readonly
        // value must be final). Feed every `ref`/`out` operand through the
        // once-check: a first, non-loop write is admitted as the legitimate
        // single assignment (placement is separately gated by
        // checkRefOutFieldOperand while `inConstructor_`); a SECOND one, or any
        // such write textually inside a loop, is rejected. The check no-ops on
        // non-field operands (a local/param is not a FieldSymbol) and outside
        // the readonly ctor mode, so inline `out var x`, plain `out local`, and
        // all non-ctor call sites are unaffected.
        if (roCtorMode_ &&
            (a.modifier.rfind("out", 0) == 0 || a.modifier == "ref"))
            checkReadonlyOnceness(*a.value, a.value->span.begin);
        if (a.modifier.rfind("out", 0) == 0) {
            if (auto* id =
                    dynamic_cast<const ast::IdentifierExpr*>(a.value.get())) {
                // §22.4 (v0.181): an inline `out var x` declares a fresh local
                // that is definitely assigned *only on paths where this call
                // actually evaluated*. Marking it in `assigned_` here records
                // the assignment on the current (call-ran) path; the
                // short-circuit machinery (evalCond) drops it again on any
                // branch where the call was skipped. To make a later read on
                // such a skipped path an error, the name must also be tracked in
                // `declared_` — but only when it is a non-nullable reference
                // type (§7.9); value-typed and nullable inline out vars are
                // default-initialized and readable on every path, so they stay
                // untracked (as before). The owning inline forms (`out owned
                // var` / `out using var`) carry a per-path disposal obligation
                // handled by the ownership pass and are not DA-tracked here.
                // A plain `out x` / `out owned x` targets a pre-declared local
                // (already in `declared_`) and is just marked assigned
                // (§22.3 / #747).
                //
                // fix #5335 (§7.9 / §21.1 / §21.6, v0.313): key by the local
                // the argument resolved to. Sema anchors the inline `out var`
                // local on this very IdentifierExpr
                // (ExprTypecheck_Exprs.cpp:9530 `lsym->decl = id`) before it
                // visits the node, so this site and a later read of the same
                // out var agree on the key, and an `out var t` that shadows an
                // outer unassigned `t` no longer discharges the outer one's
                // §7.9 obligation. Falls back to the name key for a plain
                // `out x` targeting an `out` PARAMETER (no LocalSymbol).
                DaKey k = declKey(localDeclNode(ctx_, *id), id->name);
                if (a.modifier == "out var" && inlineOutVarNeedsDA(*id))
                    declared_.insert(k);
                assigned_.insert(k);
                return;  // pure write — not a read
            }
        }
        // §29.11 point 3 (#1353): passing a bound lazy query as an argument
        // (not ref/out) consumes it — the single-enumeration right transfers
        // to the callee.  In well-typed Bezel the parameter type must be
        // IEnumerable<T> (or a supertype), so any non-ref/non-out lazy arg
        // is a Point 3 consumption. per §29.11 v0.165
        if (a.modifier != "ref") {  // not a ref arg (ref is still a read)
            if (const auto* id =
                    dynamic_cast<const ast::IdentifierExpr*>(a.value.get())) {
                // fix #8787: §29.8's "passing it as an `IEnumerable<T>`/
                // `IAsyncEnumerable<T>` argument" for a single-consumption
                // iterable.
                if (isLazyEnumerableExprType(*a.value) ||
                    isSingleUseIterableLocal(*id)) {
                    checkRead(*id);  // DA assignment check
                    markLazyConsumed(*id, "IEnumerable<T> argument");
                    return;  // consumed — treated as a read+consume
                }
            }
        }
        visitExpr(*a.value);
    }

    // §22.3: seed the callee's `out` parameters as declared-but-unassigned.
    // By-value and `ref` params are definitely-assigned on entry (the caller
    // bound them) and are not tracked here. Shared by every body-form entry
    // point (`run`, `runExpressionBody`) so they cannot drift apart.
    void seedOutParams(const std::vector<ast::Param>& params) {
        for (const auto& p : params) {
            if (!p.name.empty() && p.modifier.rfind("out", 0) == 0 &&
                p.modifier.rfind("out var", 0) != 0) {
                // "out" or "out owned" — callee must assign. "out var"
                // is a caller-side inline-decl modifier, not a callee
                // param mode, so it's excluded here (no method body uses
                // "out var" as a param modifier; the check is belt-and-
                // suspenders).
                outParams_.insert(p.name);
                // fix #5335: an `out` PARAMETER has no LocalSymbol (an
                // `ast::Param` is not a Node and sema mints no local for it),
                // so it keys by the name-interned fallback — matching the
                // read/write sites, which fall back the same way whenever
                // `resolvedLocal` yields null for a parameter reference.
                declared_.insert(nameKey(p.name));
                // Intentionally NOT inserted into assigned_ — starts unassigned.
            }
        }
    }

    // §22.3: check that every out-parameter is in assigned_ at the current
    // program point. Reports an error for each unassigned one. `loc` is the
    // source location to attach the diagnostic (null → no location).
    void checkOutParams(const SourceLocation* loc) {
        for (auto name : outParams_) {
            if (!assigned_.count(nameKey(name))) {
                SourceLocation sl;
                if (loc) sl = *loc;
                ctx_.diagnostics().report(
                    Severity::Error, sl,
                    std::string("out parameter `") + std::string(name) +
                    "` is not definitely assigned on every exit path "
                    "(§22.3 — the callee must assign every `out` parameter "
                    "before returning)");
            }
        }
    }

    // §7.9 (Appendix C.1) / §22.7 (v0.184): at a constructor's normal exit — a
    // fall-off or an explicit `return` — every non-nullable field the class must
    // initialize (`fieldsNeedingInit_`) must be definitely assigned on THIS path
    // (`assignedFields_`, threaded as the all-paths join over branches, loops,
    // and case arms). A field missing here is exactly §7.9's forbidden state: an
    // object escaping construction with a non-nullable field unset — a null
    // dereference (SIGSEGV) on first read. The all-paths join makes this sound
    // where the ownership pass's earlier *any-path* collector (Slice O9) was not:
    // a field assigned on only some branch/arm/loop paths is now caught, while a
    // field assigned on every LIVE branch (including one whose sibling diverges,
    // #1755) is accepted. This is the §7.9 normal-exit completeness gate; the
    // ownership pass retains only the no-explicit-constructor screen (a class
    // with such a field and no constructor at all — a shape this pass never
    // visits). No-ops outside a constructor (`fieldsNeedingInit_` is empty). A
    // `this(...)` chain seeds every field as assigned (runConstructor), so a
    // delegating constructor reports nothing here. per §7.9, Appendix C.1
    //
    // fix #4001: `recordCtorMode_` reaches this gate too — a record
    // constructor's own §7.9 obligation for a body field/auto-property
    // (runRecordConstructor populates `fieldsNeedingInit_`/`assignedFields_`
    // identically, minus the class-only observation gate). fix #4015:
    // `staticCtorMode_` reaches it the same way, for a static constructor's
    // static-field obligation. No-ops outside all three modes
    // (`fieldsNeedingInit_` is empty then regardless).
    void checkCtorFieldCompletion(const SourceLocation* loc) {
        if (!ctorMode_ && !recordCtorMode_ && !staticCtorMode_) return;
        for (auto n : fieldsNeedingInit_) {
            if (!assignedFields_.count(n)) {
                SourceLocation sl;
                if (loc) sl = *loc;
                // fix #4699 (§9.9, v0.307, proposal 0107): when the
                // field's type carries the §9.9 constructor-only property,
                // append that to the §7.9 diagnostic so the §9.9 reason the
                // field MUST be initialized (the type has no well-defined
                // default) is named — rather than a generic "non-nullable
                // field" reading that misses the §9.9 root cause.
                std::string msg =
                    std::string("constructor does not initialize non-nullable "
                                "field `") +
                    std::string(n) +
                    "` (§7.9 — every constructor's normal-exit path must "
                    "assign it, or chain to `this(…)`)";
                if (constructorOnlyTypedFields_.count(n)) {
                    msg += " — the field's type is a constructor-only record "
                           "(\xC2\xA7""9.9), which has no well-defined "
                           "default value";
                }
                ctx_.diagnostics().report(Severity::Error, sl, msg);
            }
        }
    }

    // fix #2187 / §22.8: enforce single-assignment of a `readonly` field within
    // a constructor body. Called at every AssignmentStmt (any op: `:=`, `??=`,
    // compound) while `roCtorMode_`. Resolving the target to its FieldSymbol
    // covers every receiver shape uniformly — `this._f`, `TypeName._s`, and a
    // bare `_f` — and reads the declared `readonly` modifier directly. A field
    // that is already in `readonlyMaybeAssigned_` (from an earlier body
    // assignment on a reaching path, or from a field initializer seeded at body
    // entry) is being assigned a SECOND time; an assignment textually inside a
    // loop body could recur on a later iteration. Both break §22.8's
    // single-assignment rule (§7.4/§21.1) and are rejected. A first, non-loop
    // assignment records the field and is admitted (the legitimate single
    // assignment, including the conditional-single-across-branches shape, which
    // the per-branch reset + union join keeps accepted). Placement (assignment
    // outside any constructor) is a separate check — checkReadonlyAssignment in
    // ExprTypecheck.cpp; this one only adds the once-ness §7.4's soundness needs.
    void checkReadonlyOnceness(const ast::Expr& target,
                              const SourceLocation& loc) {
        if (!roCtorMode_) return;
        auto* fs = dynamic_cast<FieldSymbol*>(ctx_.exprSymbol(target));
        if (!fs) return;
        bool isReadonly = false;
        for (auto mod : fs->modifiers)
            if (mod == "readonly") { isReadonly = true; break; }
        if (!isReadonly) return;
        std::string_view name = fs->name;
        if (inLoopDepth_ > 0) {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                std::string("cannot assign to readonly field `") +
                std::string(name) +
                "` inside a loop — a readonly field is assigned exactly once, "
                "and a loop body could assign it on more than one iteration "
                "(§22.8 single-assignment)");
            return;
        }
        if (readonlyMaybeAssigned_.count(name)) {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                std::string("cannot assign to readonly field `") +
                std::string(name) +
                "` more than once — a readonly field is assigned exactly once "
                "across its field initializer and constructor body "
                "(§22.8 single-assignment)");
            return;
        }
        readonlyMaybeAssigned_.insert(name);
    }

    void checkRead(const ast::IdentifierExpr& id) {
        if (id.name == "this" || id.name == "base") return;
        // fix #5335 (§7.9 / §2.7 rule 1, v0.313): consult the SAME key the
        // declaration and write sites used — the introducing node of the local
        // this read resolves to. Name keying conflated a read of the OUTER
        // `t` with the block-local `t` that shadowed it (§21.1 / §21.6), so a
        // nested declaration's initializer made the outer read look assigned.
        // Falls back to the name key when sema resolved no local here, which
        // keeps the #5314 by-name behaviour for the cases it preserved.
        DaKey k = declKey(localDeclNode(ctx_, id), id.name);
        // Only flag locals declared in this method that haven't been
        // assigned. Fields, params, and outer scopes pass silently.
        if (declared_.count(k) && !assigned_.count(k)) {
            // fix #5314 (§7.9 / §2.7 rule 1, v0.313): `declared_`/`assigned_`
            // are keyed by NAME, so a nested-block local that shadows a
            // PARAMETER (or a field) leaves the name in `declared_` yet drops
            // it from `assigned_` at the block's join; a later read that sema
            // resolved to the parameter/field (never a local) then looked like
            // an unassigned local. A read is a tracked-local read only when it
            // resolves to a local — or to an `out` parameter, which is seeded
            // unassigned on purpose (§22.3). An unresolved reference keeps the
            // by-name behaviour.
            if (Symbol* rs = ctx_.exprSymbol(id))
                if (!dynamic_cast<LocalSymbol*>(rs) &&
                    !outParams_.count(id.name))
                    return;
            ctx_.diagnostics().report(
                Severity::Error, id.span.begin,
                std::string("read of unassigned local `") +
                std::string(id.name) +
                "` (definite-assignment rule — every read must follow "
                "an assignment on every reaching path)");
        }
    }

    // ---- §22.7 (v0.184) construction-time observation helpers (ctor mode) ----

    // The `base(...)`/`this(...)` chaining call, if this constructor has one —
    // the body's first ExpressionStmt of a CallExpr on `this`/`base`
    // (Node.hpp). Null otherwise (implicit `base()`). `isThis` is set true
    // for `this(...)`, false for `base(...)` (written only when a chain call
    // is returned) — fix #3624: forwards to the ONE §12.8 chain-call
    // recognizer (`ast::chainCallOfStmt`, Node.hpp) so callers no longer
    // re-derive the this/base discrimination with a second `dynamic_cast` on
    // the callee.
    static const ast::CallExpr* getChainingCall(const ast::ConstructorDecl& cd,
                                                bool& isThis) {
        if (cd.body.empty() || !cd.body.front()) return nullptr;
        return ast::chainCallOfStmt(*cd.body.front(), isThis);
    }

    // §22.7 rule 1: report a synchronous `this`-observation that is not admitted
    // at the current program point — in the chaining position (no field yet
    // assigned) it is always an error; otherwise it is an error iff some
    // §7.9-strict field is not definitely assigned on every reaching path.
    // `what` names the observation form for the diagnostic. Returns nothing;
    // one diagnostic per unadmitted observation.
    //
    // fix #4014: also active under `recordCtorMode_`. Rule 1's own text states
    // the hazard generically — "a synchronous observation of `this` ... is
    // admitted only at points where every field ... [§7.9] requires to be
    // explicitly initialized is definitely assigned" — and its stated purpose,
    // "keep §7.9's guarantee true while `this` is under construction", already
    // covers records: §7.9 governs a record's non-nullable body field/
    // auto-property identically to a class's (fix #4001, §9.4). Only rule 2
    // (virtual dispatch, guarded separately in `checkVirtualDispatch`) depends
    // on the class-specific base-first-construction footgun; rule 1's hazard —
    // an ordinary instance method reading a not-yet-assigned field through
    // `this` — is independent of inheritance and reproduces identically on a
    // record's own (sealed, non-virtual) instance methods (issue #4014).
    void gateObservation(const SourceLocation& loc, const std::string& what) {
        if (!ctorMode_ && !recordCtorMode_) return;
        if (inChainingPosition_) {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "cannot observe `this` (" + what +
                ") in the chaining position — `base(...)`/`this(...)` arguments "
                "run before any field of the declaring class is assigned "
                "(§22.7, v0.184)");
            return;
        }
        for (auto n : fieldsNeedingInit_) {
            if (!assignedFields_.count(n)) {
                ctx_.diagnostics().report(
                    Severity::Error, loc,
                    "cannot observe `this` (" + what +
                    ") before non-nullable field `" + std::string(n) +
                    "` is definitely assigned on every path — the observation "
                    "could read an unset field, breaking §7.9's guarantee that "
                    "a fully-constructed object has every non-nullable field "
                    "set (§22.7, v0.184)");
                return;
            }
        }
    }

    // fix #3583 (§22.8 step 0 / §22.10 / §22.7 rule 1, v0.286), WIDENED by
    // fix #3829 (§12.8 / §22.10, v0.291): a read of a field, auto-property, or
    // §22.10 PRIMARY-CONSTRUCTOR PARAMETER of `this` in the chaining position.
    //
    // §22.7 rule 1's gate above deliberately excludes a field read — "a field
    // or auto-property read is backing storage … its own §7.9/§28.8.1 DA rules
    // apply" — and a primary-constructor parameter resolves to a (compiler-
    // generated) FieldSymbol, so it fell into that exclusion and nothing
    // checked it. But its §7.9 rule is not the one that applies here: §22.8
    // puts the capture of those parameters at **step 0 of the chained-to
    // primary**, and says in as many words that a chaining constructor does not
    // run it:
    //
    //   "A constructor that chains via `this(...)` **skips steps 0 and 2** …
    //    (Step 0 is vacuous for such a constructor anyway: … primary-parameter
    //    capture happens inside the chained-to primary.)"
    //
    // Step 1 (the chain call, arguments included) is evaluated BEFORE that
    // step 0, so on every ordering the slot read here is unwritten. §22.10's
    // scope list agrees from the other side: the parameters are in scope
    // "Inside field initializers", "Inside the inheritance clause's base call"
    // and "Inside the body of any method, property, constructor, or destructor"
    // — and §12.8 puts the chaining position outside the body ("it is
    // syntactically distinct from the body's statements").
    //
    // This was memory-unsafe rather than merely undefined: with §22.8 step 0
    // ALSO running at the `new` site under a blind argument-i/field-i pairing,
    // the slot held whatever the convenience constructor's i-th argument was,
    // and `class B(n: int, s: string)` + `constructor(v: int, w: int)
    // this(v, s);` + `new B(5, 9)` loaded the integer 9 as a string pointer and
    // SIGSEGVed (issue 3562). Removing that store — which #3583 does, because
    // §22.8 forbids it — would have turned the crash into a quiet read of the
    // calloc zero. It is rejected instead, which is the outcome issues 3562 and
    // 3585 both recommend. (issue 3585 asks the spec to state the rule
    // explicitly; this implements the reading its own Recommendation gives, and
    // is recorded there.)
    //
    // #3583 landed only the primary-constructor-parameter half (`fs->posParam`
    // required below). §12.8 states the GENERAL rule of which that is one
    // instance — "it may **not** read a field or auto-property of the object
    // under construction — nor, in a class with a primary constructor, a
    // primary-constructor parameter" (§12.8, v0.291) — and §22.10 gives the
    // same fact from the field side: "as is reading any field or auto-property
    // of the not-yet-constructed `this` from that position, for the same
    // reason: a `this(...)`/`base(...)` argument runs before any field of the
    // declaring class is assigned" (§22.10, v0.291). A primary-constructor
    // parameter, a plain field, and an auto-property's backing storage are all
    // the SAME underlying fact — a FieldSymbol (or auto-property storage) with
    // no value yet in the chaining position — so #3829 widens this ONE
    // predicate to cover all three rather than adding a second one (issue
    // 3829, measured: `constructor(v: int) this(v, _f); end constructor;`
    // compiled cleanly before this fix, reading `_f`'s not-yet-initialized
    // storage).
    void gateChainPositionFieldRead(const ast::Expr& e,
                                    const SourceLocation& loc) {
        // fix #4066: gate this on `ctorMode_ || recordCtorMode_` (mirroring
        // gateObservation, fix #4014) — §12.8 / §22.10's "any field or
        // auto-property of the not-yet-constructed `this`" rule is independent
        // of inheritance and reproduces on a record identically. Records have
        // no primary-constructor parameter arm to worry about (§22.10 admits
        // none on records either), so the rule itself is uniform; only the
        // gate's activation and the declaring-type check below needed the
        // parallel arm. Without this, `this(this.Field)` on a record compiles
        // clean and SIGSEGVs at runtime (issue #4066's own repro).
        if (!(ctorMode_ || recordCtorMode_) || !inChainingPosition_) return;
        if (auto* fs = dynamic_cast<FieldSymbol*>(ctx_.exprSymbol(e))) {
            if (!fs->parent ||
                (fs->parent->kind != ast::TypeDeclKind::Class &&
                 fs->parent->kind != ast::TypeDeclKind::Record))
                return;
            // §12.8: "the only reads a `base(...)`/`this(...)` argument may
            // make are of the constructor's own parameters, constants, and
            // statics" — a static field has no per-instance storage and does
            // not depend on `this` being constructed, so it is admitted. A
            // primary-constructor parameter is never static (§22.10 admits no
            // `static` modifier on a primary-constructor parameter), so this
            // check cannot exempt the `fs->posParam` arm below.
            for (auto mod : fs->modifiers)
                if (mod == "static") return;
            if (fs->posParam) {
                ctx_.diagnostics().report(
                    Severity::Error, loc,
                    std::string("cannot read primary-constructor parameter `") +
                    std::string(fs->name) +
                    "` in the chaining position — the primary-constructor "
                    "parameters are captured as step 0 of the chained-to "
                    "primary constructor, which runs after the `this(...)` "
                    "arguments are evaluated, so the parameter has no value "
                    "here (§22.8 step 0, §22.10)");
            } else {
                // fix #4066: "declaring type" — records also reach this branch
                // (the gate's class-only check above is now widened). The
                // phrasing mirrors the existing §12.8 / §22.10 wording exactly
                // and is correct for both classes and records.
                ctx_.diagnostics().report(
                    Severity::Error, loc,
                    std::string("cannot read field `") + std::string(fs->name) +
                    "` in the chaining position — a `this(...)`/`base(...)` "
                    "argument runs before any field of the declaring type is "
                    "assigned, so the field has no value here (§12.8, §22.10)");
            }
            return;
        }
        if (auto* ps = dynamic_cast<PropertySymbol*>(ctx_.exprSymbol(e))) {
            if (ps->isIndexer || !isAutoPropertyStorageSymbol(ps, ctx_)) return;
            // fix #4066: same parallel record arm as the FieldSymbol branch
            // above — see the comment on the ctorMode_/recordCtorMode_ gate.
            if (!ps->parent ||
                (ps->parent->kind != ast::TypeDeclKind::Class &&
                 ps->parent->kind != ast::TypeDeclKind::Record))
                return;
            // §12.8 admits "the constructor's own parameters, constants, and
            // statics". A static auto-property is already excluded ABOVE, by
            // `isAutoPropertyStorageSymbol`: both the local collector
            // (SymbolCollection.cpp's hasAstAutoPropertyDecl) and the export
            // path (ModuleMetadataBuilder.cpp) refuse to classify a `static`
            // auto-property as auto-property storage, so control never reaches
            // here for one. The loop below is therefore REDUNDANT TODAY and is
            // kept only as a defence in depth: if that classification is ever
            // widened to admit statics, this gate must not start rejecting
            // them. `static_auto_property_control_accepted` pins the observable
            // behaviour so the guarantee survives either mechanism.
            for (auto mod : ps->modifiers)
                if (mod == "static") return;
            // fix #4066: "declaring type" — same rationale as the FieldSymbol
            // branch above.
            ctx_.diagnostics().report(
                Severity::Error, loc,
                std::string("cannot read auto-property `") +
                std::string(ps->name) +
                "` in the chaining position — a `this(...)`/`base(...)` "
                "argument runs before any field of the declaring type is "
                "assigned, so the auto-property's backing storage has no "
                "value here (§12.8, §22.10)");
        }
    }

    // §22.7 rule 2: a dispatching call on `this` to a `virtual`/`override`/
    // `abstract` member from a non-sealed (or abstract) constructor body is a
    // compile error — during construction the runtime type may be a derived
    // class whose field initializers have not run. `base.M()` is non-dispatching
    // and exempt (caller passes viaBase=true). Returns true iff it reported (so
    // the caller skips the rule-1 gate for the same site).
    //
    // fix #4014: explicitly `ctorMode_`-only (never `recordCtorMode_`). Rule 2
    // is the genuinely class-specific half of §22.7 — records "cannot derive
    // from another record or from a class" and are "implicitly sealed" (§9.6),
    // so the base-first-construction/virtual-dispatch footgun this rule guards
    // against cannot arise for one, whatever modifiers a record method happens
    // to carry. Without this guard `classSealedNonAbstract_` (computed only in
    // `runConstructor`, always false in `runRecordConstructor`) would make this
    // wrongly fire on a record whose method syntactically carries `virtual`.
    bool checkVirtualDispatch(Symbol* calleeSym, bool viaBase,
                              const SourceLocation& loc,
                              std::string_view mname) {
        if (!ctorMode_ || viaBase || classSealedNonAbstract_) return false;
        bool virt = false;
        if (auto* ms = dynamic_cast<MethodSymbol*>(calleeSym))
            virt = methodIsVirtualFamily(*ms);
        else if (auto* ps = dynamic_cast<PropertySymbol*>(calleeSym))
            virt = propIsVirtualFamily(*ps);
        if (!virt) return false;
        ctx_.diagnostics().report(
            Severity::Error, loc,
            "cannot call `virtual`/`override`/`abstract` member `" +
            std::string(mname) +
            "` on `this` from a constructor body of a non-sealed class — "
            "dispatch could reach a derived override over not-yet-initialized "
            "fields (§22.7, v0.184); make the class `sealed` (and not "
            "`abstract`), or call through `base.`");
        return true;
    }

    // True when `e` targets a field or auto-property of `this` (`this.f` or a
    // bare `f`) — a direct store that is NOT an observation and that counts
    // toward the §22.7 rule-1 gate (§22.7: direct field and auto-property
    // assignments keep their definite-assignment rules and the assignment
    // counts toward the gate). A computed (block/expression-bodied) property
    // target is excluded here — its setter is user code, an observation gated
    // elsewhere.
    bool isThisFieldOrAutoPropTarget(const ast::Expr& e, std::string_view& out) {
        Symbol* sym = nullptr;
        std::string_view name;
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
            if (!ma->target || !isNamedIdent(*ma->target, "this")) return false;
            sym = ctx_.exprSymbol(*ma);
            name = ma->member;
        } else if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
            sym = ctx_.exprSymbol(*id);
            name = id->name;
        } else {
            return false;
        }
        if (dynamic_cast<FieldSymbol*>(sym)) {
            out = name;
            return true;
        }
        // fix #3152 (§22.7 rule 1 / §2.8.2 clause 1): the STORAGE predicate.
        // `this.X` in a constructor body resolves to an IMPORTED PropertySymbol
        // whenever X is inherited from a base class in another module, and the
        // AST-only predicate answered `false` for every one of those — so the
        // store fell through to `visitExpr`, which reads it as a computed-
        // property setter invocation and gates it as an observation. MEASURED:
        // `this.W := 5;` on an imported base's auto-property was rejected under
        // §22.7 while its single-module twin ran and returned 7.
        if (auto* ps = dynamic_cast<PropertySymbol*>(sym))
            if (!ps->isIndexer && isAutoPropertyStorageSymbol(ps, ctx_)) {
                out = name;
                return true;
            }
        return false;
    }

    // fix #4029 / §7.9 (supersedes the #4015-shipped `staticCtorMode_` branch
    // this function's sibling `isThisFieldOrAutoPropTarget` briefly carried):
    // the STATIC-mode marking predicate, deliberately SEPARATE from — and
    // structurally different in KIND from — `isThisFieldOrAutoPropTarget`
    // above. That function does AST-SHAPE matching (`this.X` / bare `X`) and
    // is correct for instance/record marking because a receiver ambiguity
    // exists there (another live object of the same type could be `other.X`)
    // that only `this`/bare-name-implicit-this rules out. A static member has
    // no such receiver: exactly one storage slot exists process-wide per
    // (type, member) pair, so the question is never "which object" but
    // "which TYPE" — and §2.7 documents `TypeName.X` as the named way to
    // reach a static member, not a fallback spelling, so a shape-matching
    // predicate that recognizes only `this.X`/bare `X` necessarily misses it
    // (issue #4029's measured false reject: `TypeQ1B.Shared := "hello";`
    // inside `StaticClassQ1B`'s own static constructor rejected as "does not
    // initialize", identically for fields, auto-properties, and records).
    //
    // The fix routes through SYMBOL resolution instead of AST shape —
    // `ctx_.exprSymbol(e)` answers "what member does this expression touch"
    // for ANY spelling that resolves to one, `TypeName.X` included, mirroring
    // the existing authority `checkReadonlyOnceness` already uses
    // (`ctx_.exprSymbol(target)` with no shape restriction at all). Unlike
    // that sibling check, this predicate cannot skip the TYPE-IDENTITY guard
    // `checkReadonlyOnceness` gets to skip: `checkReadonlyOnceness` only ever
    // sees a READONLY field's assignment target, and §22.8/ExprTypecheck.cpp's
    // own placement check has ALREADY restricted where a readonly field may
    // be assigned (only the declaring type's own constructor) by the time
    // DefiniteAssignment.cpp runs — so receiver correctness there is an
    // upstream invariant, not something this file re-derives. A §7.9
    // completion-tracked static field need not be `readonly`, and NOTHING
    // restricts who may write a mutable static field (`OtherType.Shared :=
    // v;` is ordinary legal code from anywhere) — so without the identity
    // check below, a same-NAMED static field on a DIFFERENT type would
    // wrongly credit THIS type's own completion obligation and reintroduce
    // exactly the unset-field SIGSEGV this whole fix exists to close.
    //
    // The identity check doubles as the fix for the SEAM-DEBT the identical
    // reasoning implies (issue #4030): `ps->decl`/`fs->decl` is null for an
    // IMPORTED symbol, but `staticCtorType_` is always the LOCAL ast::TypeDecl
    // whose static constructor is being walked (a static constructor can only
    // be authored for a type declared in THIS compilation) — so a member
    // whose `parent->decl == staticCtorType_` cannot be an imported symbol,
    // and the `ps->decl`-dependent auto-property check below runs only after
    // that guard has already ruled the imported case out, rather than before
    // it (as the superseded `isThisFieldOrAutoPropTarget` branch did).
    // MEASURED with a two-module program (base declares a public static
    // readonly field, importer's own unrelated same-named static field's
    // static constructor references the BASE's qualified name): the identity
    // check correctly declines to credit the importer's own field, and the
    // importer's own field is (correctly) still reported as unassigned.
    bool isOwnStaticMemberTarget(const ast::Expr& e, std::string_view& out) {
        if (!staticCtorType_) return false;
        Symbol* sym = ctx_.exprSymbol(e);
        if (auto* fs = dynamic_cast<FieldSymbol*>(sym)) {
            if (fs->parent &&
                fs->parent->decl ==
                    static_cast<const ast::Node*>(staticCtorType_)) {
                out = fs->name;
                return true;
            }
            return false;
        }
        if (auto* ps = dynamic_cast<PropertySymbol*>(sym)) {
            if (ps->isIndexer) return false;
            if (!ps->parent ||
                ps->parent->decl !=
                    static_cast<const ast::Node*>(staticCtorType_))
                return false;
            // Past this point `ps` is provably a LOCAL member of
            // `staticCtorType_` (see the comment above): a static constructor
            // can only be authored for a type declared in THIS compilation,
            // so `staticCtorType_` is always a local `ast::TypeDecl`, and
            // `ps->parent->decl` equals it only when `ps->parent` IS that
            // exact local TypeSymbol — an IMPORTED type's TypeSymbol has
            // `decl == nullptr` (never a local AST pointer), so the guard
            // above already excludes every imported `ps` before this line is
            // reached; `ps->decl` cannot be null here. MEASURED with a
            // two-module program (importer's own static constructor writes
            // `ImportedType.SomeProperty := v;`, a genuinely imported
            // PropertySymbol reaching this function): the guard above
            // returns false without this line ever running, and the
            // importer's own same-shaped field is correctly still reported
            // unassigned (no false accept from a name collision either).
            // SEAM-DEBT: #4030 read is guarded unreachable-for-imports by the identity check above, measured with a two-module program (see this comment)
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd || pd->isIndexer ||
                pd->bodyKind != ast::PropertyBodyKind::Auto)
                return false;
            bool isStatic = false, isAbstract = false;
            for (auto mod : ps->modifiers) {
                if (mod == "static") isStatic = true;
                else if (mod == "abstract") isAbstract = true;
            }
            if (!isStatic || isAbstract) return false;
            out = ps->name;
            return true;
        }
        return false;
    }

    // §22.7 rule 1: a `this`-receiver call in a constructor body is an
    // observation. Detects the two receiver-`this` call shapes (`this.M(...)`/
    // `base.M(...)` and the implicit-`this` bare `M(...)`), applies rule 2
    // (virtual dispatch) then, unless rule 2 fired, the rule-1 gate, and visits
    // the arguments for their own observations and local DA. Returns true iff
    // the call was a receiver-`this` call it handled (so the caller returns).
    //
    // fix #4014: reached under `recordCtorMode_` too (rule 1 generalizes; see
    // `gateObservation`). `checkVirtualDispatch` stays a no-op under
    // `recordCtorMode_` (its own `!ctorMode_` guard), so a record's instance
    // call is checked by rule 1 alone, exactly as the issue's recommendation
    // describes.
    bool visitCtorCall(const ast::CallExpr& ce) {
        if ((!ctorMode_ && !recordCtorMode_) || !ce.callee) return false;
        bool viaThis = false, viaBase = false;
        std::string_view mname;
        if (auto* ma =
                dynamic_cast<const ast::MemberAccessExpr*>(ce.callee.get())) {
            if (ma->target && isNamedIdent(*ma->target, "this")) {
                viaThis = true;
                mname = ma->member;
            } else if (ma->target && isNamedIdent(*ma->target, "base")) {
                viaBase = true;
                mname = ma->member;
            }
        } else if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                       ce.callee.get())) {
            // A bare call to a non-static instance method is an implicit-`this`
            // call (an observation). `this(...)`/`base(...)` chaining calls are
            // handled in runConstructor and never reach here as body statements.
            if (id->name != "this" && id->name != "base") {
                if (auto* ms =
                        dynamic_cast<MethodSymbol*>(ctx_.exprSymbol(*id))) {
                    bool isStatic = false;
                    for (auto m : ms->modifiers)
                        if (m == "static") isStatic = true;
                    if (!isStatic) {
                        viaThis = true;
                        mname = id->name;
                    }
                }
            }
        }
        if (!viaThis && !viaBase) return false;
        Symbol* calleeSym = ctx_.exprSymbol(*ce.callee);
        // §22.7 rule 1 (v0.184, #1752): when the callee resolves to a field or
        // an auto-property, `this.X(...)`/`base.X(...)` is *not* an instance-
        // call observation — it is a field/auto-prop READ (already excluded
        // from the gate; see visitCtorMemberAccess) followed by an ordinary
        // invocation of the function VALUE that read produced. Invoking a
        // function value has no bearing on `this` — only a call whose
        // *receiver* is `this`/`base` (a method or computed-property accessor
        // invocation) is the observation rule 1 describes. Do not recurse into
        // the callee (its receiver is `this`/`base`, already accounted for as
        // a non-observing read); just visit the call arguments.
        // fix #3152: the STORAGE predicate — an IMPORTED function-typed
        // auto-property invoked as `this.F(...)` is the same field-read-then-
        // invoke shape as a local one, and the AST-only predicate called it a
        // method-on-`this` observation.
        if (dynamic_cast<FieldSymbol*>(calleeSym) ||
            isAutoPropertyStorageSymbol(calleeSym, ctx_)) {
            for (const auto& a : ce.args) visitCallArg(a);
            return true;
        }
        bool reported =
            checkVirtualDispatch(calleeSym, viaBase, ce.span.begin, mname);
        if (!reported)
            gateObservation(ce.span.begin,
                            "instance call `" + std::string(mname) + "`");
        // Visit arguments for their own observations / DA / lazy tracking —
        // but not the callee (its `this`/`base` receiver is this observation,
        // already accounted for).
        for (const auto& a : ce.args) visitCallArg(a);
        return true;
    }

    // §22.7 rule 1: a read of a member of `this`/`base` in a constructor body.
    // A field or auto-property read is backing storage — NOT an observation
    // (its own §7.9/§28.8.1 DA rules apply). A computed (block/expression-
    // bodied) property read is an accessor invocation — an observation (rule 1,
    // and rule 2 if virtual). Returns true iff `e` was a `this`/`base` member
    // access it handled (so the caller does not recurse into the receiver and
    // wrongly flag it as a bare-`this` observation).
    //
    // fix #4014: reached under `recordCtorMode_` too — see `gateObservation`.
    // `base` is unreachable for a record (§9.6: a record has no base class
    // other than the implicit `Object` root, which declares no computed
    // property this gate would fire on), so in practice only the `this` arm
    // is live here for a record; kept uniform with the class path rather than
    // special-cased.
    bool visitCtorMemberAccess(const ast::MemberAccessExpr& ma) {
        if ((!ctorMode_ && !recordCtorMode_) || !ma.target) return false;
        bool viaThis = isNamedIdent(*ma.target, "this");
        bool viaBase = isNamedIdent(*ma.target, "base");
        if (!viaThis && !viaBase) return false;
        if (auto* ps = dynamic_cast<PropertySymbol*>(ctx_.exprSymbol(ma))) {
            // fix #3152 (§22.7 rule 1 / §2.8.2 clause 1): the STORAGE
            // predicate. MEASURED — `var t := base.W;` on an imported base's
            // auto-property, read before a local non-nullable field is
            // assigned, was rejected as "cannot observe `this` (property `W`)"
            // while its character-identical single-module twin compiled and
            // ran. An auto-property read is backing storage, not an accessor
            // invocation, wherever it was declared.
            if (!ps->isIndexer && !isAutoPropertyStorageSymbol(ps, ctx_)) {
                bool reported = checkVirtualDispatch(ps, viaBase, ma.span.begin,
                                                     ma.member);
                if (!reported)
                    gateObservation(ma.span.begin,
                                    "property `" + std::string(ma.member) + "`");
            }
        }
        // fix #3583 (§22.8 step 0 / §22.10), widened by fix #3829 (§12.8 /
        // §22.10): the `this.p` spelling of a field, auto-property, or
        // primary-constructor parameter in the chaining position. §22.10's
        // capture rule makes a primary-constructor parameter a compiler-
        // generated field, so both spellings reach the same unwritten slot.
        gateChainPositionFieldRead(ma, ma.span.begin);
        // Field / auto-property / method-group / unresolved: not an
        // observation; do not recurse into the `this`/`base` receiver.
        return true;
    }
};

// §22.3 (fix #2595): does this parameter list declare a callee-side `out`
// parameter (plain `out` or `out owned`)? The `out var` spelling is a
// caller-side inline-declaration modifier, never a parameter mode — same
// exclusion MethodDA::seedOutParams makes.
bool hasOutParam(const std::vector<ast::Param>& params) {
    for (const auto& p : params) {
        if (!p.name.empty() && p.modifier.rfind("out", 0) == 0 &&
            p.modifier.rfind("out var", 0) != 0)
            return true;
    }
    return false;
}

// fix #4011 / §7.9: forward-declared so checkMember's NestedTypeMember arm
// (below) can run the same no-ctor screen checkTopDecl runs for a top-level
// record — defined after checkRecordNoCtorFieldCompletion, further down this
// file.
void checkNoCtorScreenForType(const ast::TypeDecl& td, SemaContext& ctx);

// `enclosing` is the type whose members are being walked (null for extension
// members and top-level free code). §22.7 construction-time `this`-observation
// checking's TWO rules split by class-specificity (fix #4014, correcting an
// earlier premise here that treated "the observation gate" as one indivisible
// class-only unit): rule 1 (the observation gate — `gateObservation`,
// `visitCtorCall`, `visitCtorMemberAccess`) runs for a RECORD's non-static
// constructor too (`runRecordConstructor`/`recordCtorMode_`), because its
// hazard — an ordinary instance-method/property read of a not-yet-assigned
// field through `this` — is independent of inheritance and its stated purpose
// is to keep §7.9's guarantee true, which already covers records (fix #4001,
// §9.4). Rule 2 (`checkVirtualDispatch`, no virtual dispatch from a
// non-sealed class's constructor) stays genuinely class-only — records
// "cannot derive from another record or from a class" and are "implicitly
// sealed" (§9.6), so the base-first-construction/virtual-dispatch footgun
// cannot arise for one; `checkVirtualDispatch` enforces this with its own
// `ctorMode_`-only guard rather than by omission. Interfaces/enums/choices
// still get the ordinary local-DA walk unchanged — neither §22.7 nor §7.9's
// field obligation applies to them.
// F5 #4694 fix-forward (stdlib §5, §29.11, v0.360): three shapes of a STORED
// `GroupBy` binding (`var g := xs.GroupBy(k);`, annotated or not) stay
// REJECTED, decline-with-reasons, because the shared bound-lazy-query
// lowering under them is unsound today. The same shapes crash for a stored
// `Where` too (#9477), so this is no GroupBy rule; it only keeps F5 from
// newly admitting a crash:
//   * `move g` (the #5612 single-use argument wrapper treats the argument as a
//     borrow and disposes it after the call, though the `owned` callee kept
//     it);
//   * a `for` over `g`, or over a deferred chain rooted at `g`, whose body
//     contains an `await` (the lazy enumerator does not survive the
//     suspension);
//   * a capture of an ANNOTATED `g` by a lambda (the annotated binding holds
//     the single-use wrapper, which the closure reads as null).
// The walk visits every statement kind and every sub-expression, and descends
// into lambda bodies (numbering each, so a reference whose declaration lies in
// an enclosing body is a capture).
class StoredGroupByDeclines {
public:
    explicit StoredGroupByDeclines(SemaContext& ctx) : ctx_(ctx) {}
    void run(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        stmts(body);
    }

private:
    SemaContext& ctx_;
    int lambda_ = 0;
    int nextLambda_ = 0;
    // Stored-GroupBy declaration -> the lambda body (0 = the member body) it
    // is declared in.
    std::unordered_map<const ast::Node*, int> declLambda_;
    std::unordered_set<const ast::Node*> annotated_;

    static bool isBareLazyGrouping(const TypeRef* t) {
        if (!t || t->kind != TypeRef::Kind::Named || t->declaration ||
            t->astNode || !t->importedName.empty() || t->genericArgs.empty())
            return false;
        const TypeRef* elem = t->genericArgs[0];
        return elem && elem->headName() == "IGrouping";
    }
    static bool isLazy(const TypeRef* t) {
        return t && t->kind == TypeRef::Kind::Named && !t->declaration &&
               !t->astNode && !t->genericArgs.empty() &&
               t->importedName.empty();
    }
    const ast::Node* storedDeclOf(const ast::Expr* e) const {
        auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
        if (!id) return nullptr;
        auto* ls = dynamic_cast<LocalSymbol*>(ctx_.exprSymbol(*id));
        const ast::Node* d = ls ? ls->decl : nullptr;
        return (d && declLambda_.count(d)) ? d : nullptr;
    }
    // The stored binding at the root of `e` through deferred operators
    // (`g.Where(..).Select(..)`), or null.
    const ast::Node* chainRoot(const ast::Expr* e) const {
        while (e) {
            if (const ast::Node* d = storedDeclOf(e)) return d;
            auto* c = dynamic_cast<const ast::CallExpr*>(e);
            if (!c || !c->callee) return nullptr;
            auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(c->callee.get());
            if (!ma || !ma->target || !isLazy(ctx_.exprType(*c))) return nullptr;
            e = ma->target.get();
        }
        return nullptr;
    }
    void report(const ast::Expr& at, const std::string& what) {
        ctx_.diagnostics().report(
            Severity::Error, at.span.begin,
            what + " is not supported yet: the bound lazy query's "
                   "lowering is unsound for this shape (§29.11; follow-up "
                   "#9477). Consume the binding inside its own scope without "
                   "suspending, or materialize it first with `.ToArray()`");
    }

    static void stmtList(const std::vector<std::unique_ptr<ast::Stmt>>& v,
                         const std::function<void(const ast::Expr*)>& onExpr,
                         const std::function<void(const ast::Stmt&)>& onStmt);
    // Every expression directly owned by statement `s`, and every nested
    // statement list, in source order. Kinds without an expression or a body
    // (break, continue, a local type) have nothing to visit.
    static void eachPart(const ast::Stmt& s,
                         const std::function<void(const ast::Expr*)>& onExpr,
                         const std::function<void(const ast::Stmt&)>& onStmt) {
        auto list = [&](const std::vector<std::unique_ptr<ast::Stmt>>& v) {
            stmtList(v, onExpr, onStmt);
        };
        if (auto* d = dynamic_cast<const ast::LocalDecl*>(&s)) {
            onExpr(d->initializer.get());
        } else if (auto* cd = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            onExpr(cd->value.get());
        } else if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(&s)) {
            onExpr(rs->value.get());
        } else if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            onExpr(es->expr.get());
        } else if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            onExpr(as->target.get());
            onExpr(as->value.get());
        } else if (auto* ts = dynamic_cast<const ast::ThrowStmt*>(&s)) {
            onExpr(ts->value.get());
        } else if (auto* is = dynamic_cast<const ast::IfStmt*>(&s)) {
            onExpr(is->ifBranch.condition.get());
            list(is->ifBranch.body);
            for (const auto& b : is->elifBranches) {
                onExpr(b.condition.get());
                list(b.body);
            }
            list(is->elseBody);
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(&s)) {
            onExpr(ws->condition.get());
            list(ws->body);
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
            onExpr(fs->iterable.get());
            onExpr(fs->withExpr.get());
            list(fs->body);
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(&s)) {
            list(db->body);
        } else if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(&s)) {
            onExpr(inc->target.get());
        } else if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            onExpr(ds->value.get());
        } else if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
            onExpr(ys->value.get());
        } else if (auto* tr = dynamic_cast<const ast::TryStmt*>(&s)) {
            list(tr->body);
            for (const auto& c : tr->catches) {
                onExpr(c.guard.get());
                if (c.body) {
                    onStmt(*c.body);
                    eachPart(*c.body, onExpr, onStmt);
                }
            }
            list(tr->finallyBody);
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(&s)) {
            onExpr(cs->scrutinee.get());
            for (const auto& a : cs->arms) {
                onExpr(a.guard.get());
                onExpr(a.exprBody.get());
                list(a.stmts);
            }
        }
    }

    // Does `body` contain an `await` outside a nested lambda?
    static bool hasAwait(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        bool found = false;
        std::function<void(const ast::Expr*)> onExpr =
            [&](const ast::Expr* e) {
                common::forEachSyncSubExpr(e, [&](const ast::Expr& n) {
                    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&n))
                        if (ue->op == "await") found = true;
                    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(&n))
                        for (const auto& a : ce->arms)
                            stmtList(a.stmts, onExpr,
                                     [](const ast::Stmt&) {});
                });
            };
        stmtList(body, onExpr, [](const ast::Stmt&) {});
        return found;
    }

    void expr(const ast::Expr* e) {
        common::forEachSyncSubExpr(e, [&](const ast::Expr& n) {
            if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&n)) {
                if (ue->op == "move" && storedDeclOf(ue->operand.get()))
                    report(n, "`move` of a stored GroupBy(...) binding");
            } else if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&n)) {
                const ast::Node* d = storedDeclOf(id);
                if (d && annotated_.count(d) && declLambda_.at(d) != lambda_)
                    report(n, "capturing an annotated stored GroupBy(...) "
                              "binding in a lambda");
            } else if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(&n)) {
                const int saved = lambda_;
                lambda_ = ++nextLambda_;
                if (lam->isBlockBody) stmts(lam->stmts);
                else expr(lam->exprBody.get());
                lambda_ = saved;
            } else if (auto* ce = dynamic_cast<const ast::CaseExpr*>(&n)) {
                for (const auto& a : ce->arms) stmts(a.stmts);
            }
        });
    }
    void onStmt(const ast::Stmt& s) {
        // LOCALDECL-ONLY: a §21.1 `const` cannot bind a GroupBy result (sema rejects it).
        if (auto* d = dynamic_cast<const ast::LocalDecl*>(&s)) {
            if (d->initializer &&
                isBareLazyGrouping(ctx_.exprType(*d->initializer))) {
                declLambda_[d] = lambda_;
                if (d->type) annotated_.insert(d);
            }
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
            if (!fs->isAwait && fs->iterable && chainRoot(fs->iterable.get()) &&
                hasAwait(fs->body))
                report(*fs->iterable,
                       "an `await` inside a `for` over a stored GroupBy(...) "
                       "binding");
        }
    }
    void stmts(const std::vector<std::unique_ptr<ast::Stmt>>& v) {
        stmtList(v, [&](const ast::Expr* e) { expr(e); },
                 [&](const ast::Stmt& s) { onStmt(s); });
    }
};

void StoredGroupByDeclines::stmtList(
        const std::vector<std::unique_ptr<ast::Stmt>>& v,
        const std::function<void(const ast::Expr*)>& onExpr,
        const std::function<void(const ast::Stmt&)>& onStmt) {
    for (const auto& s : v) {
        if (!s) continue;
        onStmt(*s);
        eachPart(*s, onExpr, onStmt);
    }
}

void checkMember(const ast::Member& m, SemaContext& ctx,
                 const ast::TypeDecl* enclosing) {
    // F5 #4694 fix-forward: see StoredGroupByDeclines.
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(&m)) {
        if (md->bodyKind == ast::MethodBodyKind::Block)
            StoredGroupByDeclines(ctx).run(md->stmts);
    } else if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(&m)) {
        StoredGroupByDeclines(ctx).run(cd->body);
    } else if (auto* dd = dynamic_cast<const ast::DestructorDecl*>(&m)) {
        StoredGroupByDeclines(ctx).run(dd->body);
    } else if (auto* od = dynamic_cast<const ast::OperatorDecl*>(&m)) {
        if (od->bodyKind == ast::MethodBodyKind::Block)
            StoredGroupByDeclines(ctx).run(od->stmts);
    }
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(&m)) {
        if (md->bodyKind == ast::MethodBodyKind::Block) {
            MethodDA da(ctx);
            da.run(md->params, md->stmts);
        } else if (md->bodyKind == ast::MethodBodyKind::Expression &&
                   md->exprBody && hasOutParam(md->params)) {
            // §22.3 (v0.236, fix #2595): an expression-bodied method was never
            // walked, so its `out` parameters escaped the callee-side
            // definite-assignment obligation entirely. Walk the body as the
            // single return path it is (MethodDA::runExpressionBody).
            //
            // The walk is entered ONLY for a method that actually declares an
            // `out` parameter. That is deliberate scope control, not an
            // oversight: an expression body declares no locals, so with no out
            // parameter seeded the walker's `declared_` set is empty and the
            // §22.3 check is the only diagnosis it could produce — while
            // entering the walk unconditionally would newly subject every
            // expression-bodied method in the language to the walker's other
            // (§29.11 lazy-consumption) bookkeeping for no §22.3 benefit. The
            // residual local-DA gap for expression bodies, property accessors,
            // and lambda bodies is pre-existing and untouched here.
            MethodDA da(ctx);
            da.runExpressionBody(md->params, *md->exprBody);
        }
    } else if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(&m)) {
        MethodDA da(ctx);
        bool inClass =
            enclosing && enclosing->kind == ast::TypeDeclKind::Class;
        bool inRecord =
            enclosing && enclosing->kind == ast::TypeDeclKind::Record;
        if (!cd->isStatic && inClass) {
            da.runConstructor(*cd, *enclosing);  // §22.7 + §22.8 checking
        } else if (cd->isStatic && inClass) {
            // fix #2187 / §22.8: static-ctor readonly single-assignment.
            da.runStaticConstructor(*cd, *enclosing);
        } else if (!cd->isStatic && inRecord) {
            // fix #2207 / §22.8: record-ctor readonly single-assignment. §22.8
            // and the §7.4/#2116 narrowing it underwrites apply to records too,
            // so the #2187 exploit reproduces on records (pre-existing SEGV).
            // Enable roCtorMode_ without §22.7 rule 2's dispatch gate
            // (`checkVirtualDispatch` stays `ctorMode_`-only — records have no
            // base-first-construction/virtual-dispatch footgun, being
            // implicitly sealed with no base class, §9.6).
            //
            // CORRECTED by fix #4001: an earlier revision of this comment
            // additionally claimed "§7.9 applies to class instances, not
            // record values — records are value types with no per-instance
            // non-nullable-field set to check", and skipped the §7.9
            // fall-off completeness check on that premise. That premise does
            // not hold: §7.9's own text states the must-initialize rule
            // generically over "every non-nullable field", and §9.4 confirms
            // records are inside it by name — a record constructor's stores
            // are "governed by §22.8's once-only and §7.9's definite-
            // assignment machinery" (spec line ~1452). A record's non-
            // nullable body field or auto-property left unassigned by every
            // constructor is exactly §7.9's forbidden state, and `new R(...)`
            // reading it back SIGSEGVs identically to the class case (three
            // measured repros, issue #4001). `runRecordConstructor` now
            // tracks the SAME `fieldsNeedingInit_`/`assignedFields_` §7.9
            // obligation `runConstructor` tracks for classes and runs the
            // same `checkCtorFieldCompletion` fall-off check
            // (`recordCtorMode_`).
            //
            // CORRECTED AGAIN by fix #4014: the comment this replaces also
            // claimed the *observation gate itself* (rule 1) was class-only —
            // that was the false premise #4014 names. Rule 1's hazard (an
            // ordinary instance-method/property observation of `this` before
            // a field it reads is assigned) has nothing to do with
            // inheritance and reproduces identically on a record's own
            // sealed, non-virtual methods; only rule 2 (virtual dispatch) is
            // genuinely class-only. `recordCtorMode_` now reaches rule 1 too
            // (`gateObservation`/`visitCtorCall`/`visitCtorMemberAccess`),
            // leaving `checkVirtualDispatch` as the one piece of §22.7
            // machinery that stays class-only, guarded on its own by
            // `ctorMode_` rather than by omission here.
            //
            // A record with NO explicit constructor at all is not visited
            // here (there is no ConstructorDecl member to walk); that shape
            // is screened separately at the type level, mirroring
            // Ownership.cpp's `checkOwnedFieldDA` no-ctor screen for classes
            // (see `checkRecordNoCtorFieldCompletion` below).
            da.runRecordConstructor(*cd, *enclosing);
        } else if (cd->isStatic && inRecord) {
            // fix #4015 / §7.9: a record's static constructor previously
            // matched NONE of the branches above and fell to the plain
            // `da.run` path below — this comment used to say "Static ctors
            // on records (if admitted) are out of scope here", but they ARE
            // admitted (`static constructor()` on a record parses and
            // compiles, MEASURED) and that fall-through meant a record
            // static constructor got NEITHER readonly single-assignment
            // tracking NOR §7.9 field-completion tracking — a `static
            // readonly` field double-assigned in a record's static
            // constructor compiled with no §22.8 diagnostic, and one left
            // unassigned on some/every path SIGSEGVed on first read, exactly
            // as the class case did before fix #2187/this fix. `runStatic
            // Constructor` has nothing class-specific in it (unlike
            // `runConstructor`'s §22.7 this-observation gating), so it is
            // reused verbatim for a record's static constructor — same
            // routing precedent as `runRecordConstructor` reusing
            // `runConstructor`'s class-agnostic bookkeeping.
            da.runStaticConstructor(*cd, *enclosing);
        } else {
            // Interfaces, enums, choices, and any remaining type — readonly
            // single-assignment (§22.8) does not apply. No class this-
            // observation gating either. Plain local-DA walk.
            da.run(cd->params, cd->body);
        }
    } else if (auto* dd = dynamic_cast<const ast::DestructorDecl*>(&m)) {
        MethodDA da(ctx);
        da.run(dd->body);  // destructors have no params
    } else if (auto* od = dynamic_cast<const ast::OperatorDecl*>(&m)) {
        if (od->bodyKind == ast::MethodBodyKind::Block) {
            MethodDA da(ctx);
            da.run(od->params, od->stmts);
        }
    } else if (auto* nt = dynamic_cast<const ast::NestedTypeMember*>(&m)) {
        if (nt->decl) {
            // fix #4011 / §7.9: a nested type's OWN no-ctor obligation was
            // never checked — this arm recursed into nt->decl->members
            // (below) but never re-ran the type-level no-ctor screen for
            // nt->decl itself, so a nested record with a non-nullable field/
            // auto-property and no constructor compiled clean and SIGSEGVed
            // on first read, even though the identical top-level shape is
            // rejected by checkTopDecl. Run the same screen here, keyed on
            // nt->decl->kind exactly as checkTopDecl does.
            checkNoCtorScreenForType(*nt->decl, ctx);
            for (const auto& innerM : nt->decl->members) {
                if (innerM) checkMember(*innerM, ctx, nt->decl.get());
            }
        }
    }
}

// fix #4001 / §7.9: the record analogue of Ownership.cpp's `checkOwnedFieldDA`
// no-ctor screen. `runRecordConstructor` (above) closes §7.9's obligation for
// every DECLARED record constructor, but a record with NO explicit instance
// constructor at all has no ConstructorDecl member for checkMember to visit —
// the same shape Ownership.cpp's own comment names for classes ("a class with
// such a field and no constructor at all — a shape this pass never visits").
// A record's auto-generated positional constructor binds ONLY the declared
// POSITIONAL fields (§9.1) — positional fields never appear in `rec.members`
// (they ride `TypeDecl::positionalFields` instead, ast/Node.hpp), so this loop
// naturally sees only §9.2 body storage; a body field or auto-property the
// synthesized constructor does not bind is left at its zero-filled slot,
// which is exactly the unset-non-nullable-field state §7.9 forbids (repro 1/2
// of issue #4001: a combined-form record's explicit body field, and a body
// record's `readonly property` auto-property, both with no user constructor
// at all). Scoped to TOP-LEVEL record declarations only, mirroring
// `checkOwnedFieldDA`'s own scope — a nested record (or class) with no
// constructor is a pre-existing, shared gap in both passes (neither is called
// from the NestedTypeMember branch of `checkMember`), filed separately as
// issue #4011 rather than folded in here.
void checkRecordNoCtorFieldCompletion(const ast::TypeDecl& rec,
                                      SemaContext& ctx) {
    bool hasInstanceCtor = false;
    for (const auto& m : rec.members) {
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(m.get())) {
            if (!cd->isStatic) { hasInstanceCtor = true; break; }
        }
    }
    // fix #8097 / §9.3 / §7.9 (v0.355): a POSITIONAL record always carries the
    // §9.1 auto-generated primary, and §7.9's obligation is PER CONSTRUCTOR.
    // §9.3 (v0.355) states it: "The auto-generated primary assigns the
    // positional storage only, and §7.9's obligation is per constructor, so a
    // non-defaultable body field or auto-property is satisfied only by a field
    // initializer (§22.8); a body constructor, of any parameter list, does not
    // assign it for the primary." So for a POSITIONAL record the screen runs
    // even when the body declares constructors: a body constructor does not
    // discharge the PRIMARY's obligation, and only a field initializer
    // (§22.8) does. Before this fix the screen returned early for ANY record
    // with a body constructor, so `new R(9)` — the auto-generated primary —
    // left the body field at its zero-filled slot with no diagnostic at all.
    //
    // A BODY record (no positional list) has NO auto-generated primary: its
    // declared constructor carries the whole obligation, and
    // runRecordConstructor's own per-constructor fall-off check (every
    // declared constructor is visited via checkMember) covers it. That shape
    // is deliberately left UNCHANGED.
    const bool positional = rec.hasPositionalFields;
    // A BODY record WITH an explicit instance constructor is fully covered by
    // runRecordConstructor's own per-constructor fall-off check (every
    // declared constructor is visited via checkMember); nothing to add here.
    if (hasInstanceCtor && !positional) return;
    for (const auto& m : rec.members) {
        std::string_view name;
        SourceLocation loc;
        if (auto* f = dynamic_cast<const ast::FieldDecl*>(m.get())) {
            if (!isSevenNineStrictField(*f, ctx, rec)) continue;
            name = f->name;
            loc = f->span.begin;
        } else if (auto* p = dynamic_cast<const ast::PropertyDecl*>(m.get())) {
            if (!isSevenNineStrictAutoProp(*p, ctx, rec)) continue;
            name = p->name;
            loc = p->span.begin;
        } else {
            continue;
        }
        if (positional && hasInstanceCtor) {
            // The primary is present alongside the body constructor, and the
            // body constructor does not assign this storage FOR THE PRIMARY
            // (§9.3, v0.355). Only a field initializer (§22.8) does.
            ctx.diagnostics().report(
                Severity::Error, loc,
                std::string("non-nullable field `") + std::string(name) +
                    "` needs an initializer: this record's auto-generated "
                    "primary constructor assigns the positional storage only, "
                    "so a body constructor does not assign it for the primary "
                    "(§9.3, §7.9)");
            continue;
        }
        ctx.diagnostics().report(
            Severity::Error, loc,
            std::string("non-nullable field `") + std::string(name) +
                "` needs an initializer or a constructor that assigns it — "
                "this record declares no constructor, so its auto-generated "
                "positional constructor (which binds only the record's "
                "positional fields, §9.1) leaves it unset (§7.9)");
    }
}

// fix #4015 / §7.9: the STATIC no-ctor screen — the static-field analogue of
// checkRecordNoCtorFieldCompletion above and Ownership.cpp's checkOwnedField
// DA, and the piece issue #4015 reports missing altogether: no code anywhere
// screened "declares a non-nullable static field/auto-property, and declares
// no static constructor to assign it" for EITHER a class or a record. Unlike
// the instance-side split (Ownership.cpp for classes, this file for
// records — kept apart by §22.7's class-only this-observation gating), the
// static-completion obligation carries no such class/record asymmetry: a
// static constructor has no receiver to gate, so ONE screen covers both type
// kinds, run from checkNoCtorScreenForType below for both (that dispatcher
// already reaches both kinds via checkTopDecl and, per fix #4011, the
// NestedTypeMember arm, so a nested class's or record's static field gets
// the same screen for free). A type WITH a declared static constructor is
// fully covered by runStaticConstructor's own per-constructor fall-off check
// (every declared static constructor is visited via checkMember); nothing to
// add here for that case — mirroring the instance-side screens' own
// has-a-constructor early return.
void checkStaticNoCtorFieldCompletion(const ast::TypeDecl& td,
                                      SemaContext& ctx) {
    if (td.kind != ast::TypeDeclKind::Class &&
        td.kind != ast::TypeDeclKind::Record)
        return;
    bool hasStaticCtor = false;
    for (const auto& m : td.members) {
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(m.get())) {
            if (cd->isStatic) { hasStaticCtor = true; break; }
        }
    }
    if (hasStaticCtor) return;
    for (const auto& m : td.members) {
        std::string_view name;
        SourceLocation loc;
        if (auto* f = dynamic_cast<const ast::FieldDecl*>(m.get())) {
            if (!isSevenNineStrictStaticField(*f, ctx)) continue;
            name = f->name;
            loc = f->span.begin;
        } else if (auto* p = dynamic_cast<const ast::PropertyDecl*>(m.get())) {
            if (!isSevenNineStrictStaticAutoProp(*p, ctx)) continue;
            name = p->name;
            loc = p->span.begin;
        } else {
            continue;
        }
        ctx.diagnostics().report(
            Severity::Error, loc,
            std::string("non-nullable static field `") + std::string(name) +
                "` needs an initializer or a static constructor that "
                "assigns it (§7.9)");
    }
}

// fix #4011 / §7.9: shared dispatch so checkTopDecl (top-level types) and
// checkMember's NestedTypeMember arm (nested types) run the IDENTICAL no-ctor
// screen — before this helper, the screen was invoked only from checkTopDecl,
// so a nested record with a non-nullable field/auto-property and no
// constructor bypassed it entirely. Classes get their own analogous
// INSTANCE-side screen from the ownership pass (checkOwnedFieldDA,
// Ownership.cpp) via its own mirrored dispatch (checkNoCtorScreenForType
// there) — that pass and this one are separate translation units invoked
// from separate driver entry points (checkOwnership / checkDefiniteAssignment
// ), so neither can call into the other's TopDecl walk. fix #4015: the STATIC
// screen (checkStaticNoCtorFieldCompletion) is added here, for BOTH type
// kinds, rather than split by kind like the instance-side screens are — see
// that function's own comment for why no class/record split is needed for
// statics.
void checkNoCtorScreenForType(const ast::TypeDecl& td, SemaContext& ctx) {
    if (td.kind == ast::TypeDeclKind::Record) {
        checkRecordNoCtorFieldCompletion(td, ctx);
    }
    checkStaticNoCtorFieldCompletion(td, ctx);
}

void checkTopDecl(const ast::TopDecl& d, SemaContext& ctx) {
    if (auto* td = dynamic_cast<const ast::TypeDecl*>(&d)) {
        checkNoCtorScreenForType(*td, ctx);
        for (const auto& m : td->members) {
            if (m) checkMember(*m, ctx, td);
        }
    } else if (auto* ext = dynamic_cast<const ast::ExtensionDecl*>(&d)) {
        for (const auto& m : ext->members) {
            if (m) checkMember(*m, ctx, /*enclosing=*/nullptr);
        }
    }
}

} // namespace

bool checkDefiniteAssignment(const ast::SourceFile& src, SemaContext& ctx) {
    for (const auto& d : src.topDecls) {
        if (d) checkTopDecl(*d, ctx);
    }
    return !ctx.diagnostics().hasErrors();
}

} // namespace bezel::sema
