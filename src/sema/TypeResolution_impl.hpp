#pragma once

// Private implementation header for the type-resolution worker.
//
// Declares the `Resolver` class whose methods are defined across several
// translation units (TypeResolution.cpp and TypeResolution_*.cpp), mirroring
// the codegen split (cf. LlvmBackend_impl.hpp). This header is included ONLY
// by those implementation files; the public surface stays in
// TypeResolution.hpp (resolveTypes / primitiveFromName).
//
// `Scope` is nested as a private type of `Resolver`: an identically-named
// `bezel::sema::Scope` also exists (in ExprTypecheck.cpp), so keeping it at
// namespace scope here would be a program-wide ODR clash. As a nested type it
// cannot collide.

#include "sema/TypeResolution.hpp"  // argSatisfiesTypeBound (free fn, #4863)

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "sema/AtomicElement.hpp"  // §6.4 / #10986: AtomicFamily
#include "sema/ConstFold.hpp"   // §6.5/§17.14 (#3045): ConstShiftDomainFault
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// Walker for type-resolution. Threads a Scope* through the AST visit.
class Resolver {
public:
    Resolver(SemaContext& ctx) : ctx_(ctx) {}

    void run(const ast::SourceFile& src);

    // Slice S19: structural equality of two resolved TypeRefs. Returns
    // false (conservatively) when either is null or an Error kind — the
    // caller skips the overload-equality check rather than risk a false
    // collision on a not-yet-resolvable type. Public so other passes
    // (§22.6 overload resolution) can reuse it via the free-function
    // wrapper `bezel::sema::typeRefEqual` in TypeResolution.hpp.
    static bool typeRefEqual(const TypeRef* a, const TypeRef* b);
    // #6315: `typeRefEqual` for two refs read in ONE class scope (declaration-
    // less Named, i.e. a class type parameter, compared by spelling).
    static bool typeRefEqualSameScope(const TypeRef* a, const TypeRef* b);
    static bool typeRefEqualImpl(const TypeRef* a, const TypeRef* b,
                                 bool sameScope);

    // §12.1 (v0.181, #1560): does a derived (override) parameter type MATCH
    // a base parameter type — exactly, or via the one admitted widening
    // (base `T`, derived `T?`)? Mirrors §11.2's interface-implementation
    // nullability allowance; the reverse (base `T?`, derived `T`) is NOT a
    // match. Public so other passes (§22.6 overload-set dedup —
    // ExprTC::collectHierarchyOverloads must recognize a widened override as
    // shadowing its base declaration, not as a second, separately-callable
    // overload) can reuse it via the free-function wrapper
    // `bezel::sema::overrideParamTypeMatches` in TypeResolution.hpp.
    // `isByRefParam` (fix #11298, §11.2 clause 1 / §12.1, v0.377): true when
    // the parameter's modifier is `ref`/`out`/`out owned` — the nullability
    // widening is a BY-VALUE parameter's ("a `ref`, `out` or `out owned`
    // parameter's type matches the overridden member's exactly", because the
    // parameter aliases the caller's location and the implementation writes
    // it as well as reads it), so a by-ref parameter NEVER widens.
    static bool overrideParamTypeMatches(const TypeRef* derivedTy,
                                         const TypeRef* baseTy,
                                         bool isByRefParam = false);

    // §19.3 (#1847): is `n` the simple name of a BUILT-IN (stdlib) type — any
    // built-in class/interface/record/enum/value type the compiler resolves
    // without a user `TypeDecl` (Exception and its hierarchy, DateTime, the
    // collections, StringBuilder, …)? A thin predicate over the authoritative
    // `builtinTypeArity` table, exposed (via the free-function wrapper
    // `isBuiltinTypeName` in TypeResolution.hpp) so ExprTC's top-level
    // case-pattern validator can recognize a built-in type-test pattern
    // (`case e of IOException => …`) without re-listing the built-in name set.
    static bool isBuiltinTypeName(std::string_view n) {
        return builtinTypeArity(n) != kNotBuiltin;
    }

    // fix #8002 (§2.2 / §2.3, v0.350): the GENERIC ARITY of the §2.3
    // always-available name `n` — the arity §2.2 compares names by.
    //
    // `builtinTypeArity` states the arity of every always-available name the
    // compiler knows as a TYPE. The always-available names it does NOT state
    // are listed here with the arity the §2.3 table gives them:
    //   * `Object` — the root primitive (§8.1), arity 0.
    //   * `Console`, `Math`, `Convert`, `Environment` — the `System`
    //     auto-imported STATIC classes (§2.3 Row 8), non-generic.
    //   * `BitReader`, `BitWriter`, `ArrayBitReader`, `ArrayBitWriter`,
    //     `SlotHandle` — §2.3 Row 10 lists these WITHOUT type parameters
    //     (unlike `Array<T>`, `LinkedList<T>`, `Counter<K>`, ...), so they
    //     are non-generic.
    //   * `Counter` — §2.3 Row 10's `Counter<K>`, arity 1. The #5140 HOLD
    //     keeps `Counter` out of the always-available set, so this value is
    //     never consulted for it.
    // A name this does not know is reported as `kNotBuiltin` and the
    // conservative answer (the import claims the name) is used.
    //
    // PUBLIC (unlike `builtinTypeArity`) because the EXPRESSION-position arm
    // of the §2.3 always-available collision must decide the SAME question
    // (fix #8002): §2.2 compares names together with their generic arity, so
    // an always-available name and an imported public are ONE name only when
    // their arities agree. `src/sema/ExprTypecheck.cpp` consults this table
    // through `alwaysAvailableClaimsImportedName`, so the TYPE position and
    // the EXPRESSION position cannot drift apart.
    static int alwaysAvailableTypeArity(std::string_view n);

    // fix #8002 (§2.2 / §2.3, v0.350): does the §2.3 always-available name
    // `n` CLAIM the bare name against an imported public of arity
    // `importedArity`?
    //
    // §2.2 *Imports* (docs/Bezel_Language_Spec.md, v0.350):
    //
    //   "For this collision rule and the shadowing rule below, names are
    //   compared together with their generic arity, the component §2.8.3
    //   rule 3 adds to a type's identifier, and every reference fixes that
    //   arity by its type-argument list ...: a non-generic `Counter` and the
    //   always-available `Counter<K>` are two names, neither colliding with
    //   nor shadowing the other ..., while an imported `Counter<T>` and
    //   `Counter<K>` collide."
    //
    // So an always-available NON-GENERIC name and an imported GENERIC public
    // are TWO names: there is no §2.2 collision and no §2.3 ambiguity, and
    // the imported public is an ordinary import, reachable at its OWN arity.
    //
    // HELD (#5140): two rows keep the pre-#8002 behaviour, because #5140
    // holds them pending their own (identifier, generic arity) ruling:
    //   * an always-available GENERIC name (`Array<T>`, `Counter<K>`,
    //     `Span<T>`, the `Task` family, ...) claims the name against an
    //     imported public of ANY arity — the same-arity collision is still
    //     the §2.3 ambiguity it has always been;
    //   * an always-available name whose arity the compiler does not know
    //     claims the name (the conservative answer).
    static bool alwaysAvailableClaimsImportedName(std::string_view n,
                                                  std::size_t importedArity);

    // §9.8 / #2325: the CLASS half of checkSerializationEligibility's
    // component-eligibility and constructor-selection checks. Split into its
    // own LATE pass — called from INSIDE typecheckExpressions() itself
    // (ExprTypecheck.cpp, via the free-function wrapper below), not as part
    // of resolveTypes() (this class's run()) — because §9.8 counts a
    // primary-constructor parameter CAPTURED into a private field (§11.1:
    // referenced in a body position — a method/property/constructor/
    // destructor body, e.g. `property Id: int => id;`) as a genuine
    // serialized component, and that classification
    // (FieldSymbol::posParamBodyRef/posParamInitRef) is only computed by
    // ExprTypecheck's OWN expression walk (ExprTypecheck_Exprs.cpp) — so this
    // check cannot run any earlier than the end of that same function.
    // Originally this was wired as a separate call the DRIVER made after
    // typecheckExpressions(); that broke the moment a test-harness pipeline
    // (which builds its own fresh SemaContext + resolveTypes +
    // typecheckExpressions independent of Driver::compileFile — there are
    // dozens of such call sites, not just the driver's) called
    // typecheckExpressions() without ALSO separately calling this — silently
    // readmitting classes that should have been rejected (verified: this
    // regressed 4 tests in serialization_tier2_classes_test.cpp before the
    // fix). Living inside typecheckExpressions() itself means every existing
    // and future caller gets it automatically, with no separate wiring to
    // remember or to miss. Public so the free-function wrapper
    // `bezel::sema::checkClassSerializationEligibilityLate` (TypeResolution.hpp)
    // — which ExprTypecheck.cpp calls — can reach it from a fresh Resolver,
    // exactly like run() itself.
    void checkClassSerializationEligibilityLate();

    // fix #3235 (§30.14 / §14.2, v0.254): the §14.2 `where T: sendable`
    // satisfaction check runs INSIDE `resolveTypes()` (from
    // `checkOneConstraint`'s `item.kind == "sendable"` arm), but
    // `FieldSymbol::posParamBodyRef` — the §22.10 captured-vs-uncaptured
    // bit that decides whether a primary-ctor parameter counts as a
    // §30.14 rule-2 storage member — is computed by ExprTypecheck's
    // OWN expression walk (`ExprTypecheck_Exprs.cpp`), which runs AFTER
    // `resolveTypes()` finishes. Reading `posParamBodyRef` at the
    // constraint site therefore answers "uncaptured" for every class,
    // and a captured primary-ctor parameter of a non-sendable type
    // passes `where T: sendable` — the accept-hole #3165 noted as
    // unresolved on the §14.2 route.
    //
    // The fix mirrors #2325's `checkClassSerializationEligibilityLate`
    // pattern: record each `where T: sendable` site in
    // `pendingSendableConstraints_` (a span, the constraint param name,
    // and the resolved argument TypeRef — the same fields the in-place
    // `report` lambda reads), DO NOT call `isSendableType` here, and
    // replay the recorded list at the tail of `typecheckExpressions()`
    // via `checkSendableConstraintsLate` (which the free function
    // `bezel::sema::checkSendableConstraintsLate` invokes, parallel to
    // `checkClassSerializationEligibilityLate`). At that point the
    // expression walk has finished, so `posParamBodyRef` is set on
    // every captured parameter, and the §30.14 storage walk in
    // `isSendableType` reads the bit correctly.
    //
    // This is also the deferred-nested (`checkDeferredNestedConstraints`)
    // path: nested sendable obligations recorded during resolve are
    // replayed through `checkOneConstraint`'s sendable arm, which
    // appends to `pendingSendableConstraints_` — same late-pass
    // discharge. No special wiring for that case.
    void checkSendableConstraintsLate();

    // §14.2 / fix #3160: §14.2 constraint check at an instantiation site
    // that does NOT have an `ast::Type` node — the receiver of a
    // `Type<...>.staticMember` access (`Ferry<Bad>.Count()`). Public so the
    // free-function wrapper `bezel::sema::checkGenericConstraintsAtExpr`
    // (TypeResolution.hpp) can call it from a fresh Resolver; same pattern
    // as `checkClassSerializationEligibilityLate` and
    // `checkSendableConstraintsLate`. See the function's own comment for
    // why the deferred-nested / deferred-type-bound paths are intentionally
    // skipped here.
    void checkGenericConstraintsAtUseSite(
        SourceLocation useSite,
        const std::vector<const ast::Type*>& argAsts,
        const std::vector<TypeRef*>& argRefs, TypeSymbol* tsym);

    // fix #4465: flush any deferred type-bound failures accumulated by the
    // immediately preceding checkGenericConstraintsAtUseSite call on THIS
    // Resolver. The deferred failures are normally reported by
    // recheckDeferredTypeBounds on the resolveTypes-time Resolver after all
    // base sets are populated, but when checkGenericConstraintsAtUseSite runs
    // on a temporary Resolver in ExprTC (checkGenericConstraintsAtExpr), that
    // Resolver is discarded without ever flushing — so the deferred failures
    // are silently dropped. This public flush is called from the ExprTC path
    // only, after all types are fully resolved, so rechecking now is safe.
    void flushDeferredTypeBoundFailures();

    // §22.12 rule 4 residual + §9.7 static-field bullet (v0.265, #3273 /
    // #3290): value-site pass for `static readonly` fields/auto-properties
    // whose declared type is a borrow-bearing record, a non-owning choice
    // that holds borrows, or a plain inline array carrying borrows. The
    // §9.7 null-source form requires every reference-typed field (and
    // every reference-typed slot of every inline-array field) of the
    // stored value to be `null`; this walk examines the initializer and
    // emits a §9.7 diagnostic when a non-null reference-typed component
    // is statically observable. CancellationToken's value-builtin flag
    // makes the predicate false there, so its `None` sentinel and the
    // every-default `token := CancellationToken.None` pass untouched.
    // Lives on Resolver for the same reason as
    // checkStaticReadonlyBareTInstantiations: it needs the diagnostic
    // stream. Called from typecheckExpressions() AFTER initializers have
    // been typechecked, so positional-argument resolution has named every
    // argument.
    void checkStaticReadonlyNullSource();

private:
    // Lookup environment in scope. A stack of scopes (module-level + per-type
    // + per-method). Each scope contributes a small name → Symbol table.
    struct Scope {
        std::unordered_map<std::string_view, Symbol*> names;
        Scope* parent = nullptr;
    };

    // fix #8213 (§27.8, v0.355): the MODULE scope of the file being resolved
    // — the DECLARATION scope of every module-level type alias (A.2
    // `TypeAliasDecl` is a TopDecl, so an alias is declared at module level
    // and nothing else).
    //
    // §27.8: "A type alias is a pure synonym — it does not create a new
    // type." An alias therefore denotes the ONE type its DECLARATION denotes,
    // and the names its body may name are the ones visible AT THAT
    // DECLARATION — the module scope (plus the alias's own generic
    // parameters). Resolving the body in the REFERENCE site's scope instead
    // lets a type parameter spelled like a builtin capture the body:
    // `type GMap := Dictionary<Guid, int>;` used inside `F<Guid>` denoted
    // `Dictionary<F's Guid, int>` instead of `Dictionary<System.Guid, int>`
    // (issue #8213).
    //
    // The pointer is set by run() (the module scope is a local there) and is
    // null in the LATE-PASS Resolvers (checkClassSerializationEligibilityLate
    // and friends), which never resolve a type; resolveNamed's alias arm falls
    // back to the reference site's scope when it is null.
    Scope* moduleScope_ = nullptr;

    SemaContext& ctx_;

    // §2.15 / issue #631: the set of dotted namespace names declared with
    // `import` in the current source file. Populated in run() from
    // src.imports and consulted in resolveNamed to gate builtin types that
    // require an explicit import (BinarySerializer / BinaryDeserializer).
    std::unordered_set<std::string> sourceImports_;

    // fix #10540 (§2.7 rule 2, v0.361): this file's OWN module's full dotted
    // name, and the module's own module-level TYPE declarations.
    //
    // §2.7 rule 2: "match the longest dotted prefix of the chain against an
    // imported module's full name (OR THE CURRENT MODULE'S)". The compiler
    // honoured only the imported half, so the current module's own name was
    // never a matchable prefix — and a module cannot import itself (§2.8.1
    // rule 4), so the spelling the rule names could never reach
    // `sourceImports_` and was unreachable in the compiler.
    //
    // `selfModuleTypes_` is the module's module-level type declarations — the
    // same set the BARE spelling reaches (§2.7 rule 1's "the current module's
    // declarations"). The method-LOCAL types (§21.10 gives those a block
    // extent, not a module extent) are NOT in it: a qualified spelling must
    // not reach past the local type's own scope rule.
    std::string selfModuleName_;
    std::vector<TypeSymbol*> selfModuleTypes_;

    // §2.2 v0.164 / #1365: import aliases declared in this source file.
    // Maps alias identifier → dotted module name.
    // E.g. `import BankingApp.Transactions as Tx;` → {"Tx" → "BankingApp.Transactions"}
    std::unordered_map<std::string, std::string> importAliases_;

    // §2.2 v0.164 / #1365: bare names ambiguous because ≥2 imported modules
    // export a public type with the same name (§2.2 collision rule). Using a
    // bare ambiguous name is a compile error; qualification resolves it.
    // fix #5172 (§2.2, v0.310): the key is the (name, arity) PAIR, not the
    // bare name — two imports exporting `Counter` (arity 0) and `Counter<T>`
    // (arity 1) are NOT ambiguous (they are distinct rule-1 types); only
    // collisions at the same (name, arity) are the §2.2 collision.
    struct PairHash {
        size_t operator()(const std::pair<std::string, std::size_t>& p) const {
            return std::hash<std::string>{}(p.first) ^
                   (std::hash<std::size_t>{}(p.second) * 0x9e3779b9);
        }
    };
    // fix #7096 (§2.2, v0.343): the collision table is a MAP now, from the
    // (name, arity) key to the ORIGIN MODULES that export it — §2.2 requires
    // the diagnostic to cite both origins ("a compile error citing both
    // origins"), and the origin modules are known only HERE, in the import
    // loop that populates the table (TypeResolution.cpp). The value is
    // SORTED and DEDUPED, so the diagnostic's text does not depend on the
    // order the imports were visited in — the same guarantee the chain-head
    // collision site gives (#7083).
    std::unordered_map<std::pair<std::string, std::size_t>,
                       std::vector<std::string>, PairHash>
        ambiguousImportNames_;

    // fix #5172 (§2.2, v0.310): every imported type is recorded here by
    // (name, arity), regardless of whether it collides with a local
    // declaration. The bare-name scope (`moduleScope.names`) still keeps
    // ONE entry per name (the current-module shadowing rule for arity=0
    // is unchanged), but a reference with `genericArgs.size() > 0` consults
    // this side table to find the arity-matching candidate. Used in
    // resolveNamed's Slice S24 arity-selecting lookup (the §2.2 v0.310
    // "arity selects among rule 1's types" rule).
    std::unordered_map<std::pair<std::string, std::size_t>, TypeSymbol*,
                       PairHash>
        importedByArity_;

    // fix #5140 (§2.3, v0.309): bare names ambiguous because an explicitly
    // imported module exports a public with the same identifier as an
    // §2.3 always-available name. Spec §2.3 says the imported public "does
    // not shadow [the always-available name] but makes the bare name
    // ambiguous in that file under §2.2's collision rule — every row
    // alike". Per the issue's HOLD note the `Counter` row of §2.3 Row 10
    // (stdlib §4.14) is NOT flipped here pending a companion spec question
    // on (identifier, generic arity) keying; this commit does not key on
    // name alone and excludes Counter to keep the held regression rows
    // green. Populated in Resolver::run from the same import loop that
    // populates `ambiguousImportNames_` (TypeResolution.cpp:308-321).
    // Reading site: resolveNamed in TypeResolution_Names.cpp (the always-
    // available resolution arm around line 2687), which emits the §2.3
    // diagnostic.
    std::unordered_set<std::string> ambiguousAlwaysAvailableNames_;

    // fix #5140 (§2.3, v0.309): the importing module (dotted name) for
    // each entry in `ambiguousAlwaysAvailableNames_`, used by the §2.3
    // diagnostic to name both collision sides. Parallel to the (single-
    // sided) `importedNameOrigin` map below.
    std::unordered_map<std::string, std::string> ambiguousAlwaysAvailableNameImportingModule_;

    // Slice S38 (§13.7 / Appendix C.2): a class's base class and
    // implemented interfaces must be at least as visible as the class.
    // Effective top-level visibility defaults to `internal`. Restricted
    // to top-level types (nested-type effective visibility per §11.6 is
    // deferred). Bases resolving to a built-in (null declaration) are
    // effectively public and skipped.
    static int effVisRank(ast::Visibility v);

    // fix #3574 (§11.6 "Nested types", v0.286): the ONE recursive walk over
    // every type this module declares — each top-level type and, transitively,
    // every type nested inside one, pre-order in declaration order. Thirteen
    // check* passes below hand-copied a one-level walk and so stopped enforcing
    // their rule at nesting depth 2; they all route through this instead.
    void forEachTypeAndNested(const std::function<void(TypeSymbol*)>& fn);

    void checkBaseVisibility();
    // §13.3 (#956): a member's signature types must be at least as visible as
    // the member (targets the clear private-type-in-non-private-member case).
    void checkMemberSignatureVisibility();

    // Slice S37 (§22.7 / Appendix C.5): a static constructor takes no
    // parameters. (The no-access-modifier rule is a parser concern.)
    void checkStaticConstructorParams();

    void checkTypeStaticCtorParams(TypeSymbol* t);

    // Slice S36 (§12.8 / Appendix C.5): a constructor may contain at
    // most one `base(...)` / `this(...)` chain call, and it must be the
    // first statement (the chaining position).
    void checkConstructorChains();

    // True if `s` is a constructor chain call: an expression statement
    // whose expression is a call on the bare identifier `this`/`base`.
    // When non-null, `*isThis` receives true for `this(...)` and false for
    // `base(...)` (written only when the function returns true) — the
    // §22.10 convenience-constructor rule below needs the two apart.
    static bool isChainCall(const ast::Stmt* s, bool* isThis = nullptr);

    void checkTypeConstructorChains(TypeSymbol* t);

    // Slice S35 (§12.6 / Appendix C.6): `async` does not combine with
    // `abstract` on a method. (An abstract async method declares a
    // Task / Task<T> return type without `async` instead.)
    void checkAsyncModifiers();

    void checkTypeAsyncModifiers(TypeSymbol* t);

    // §22.15 (v0.202, #2052): placement + signature restrictions on `pure`
    // members. A pure member is rejected on member kinds that do not admit
    // it (events, fields, destructors, static constructors), in combination
    // with `async`, on iterator methods (those whose body contains `yield`),
    // when its signature carries a `ref`/`out`/`out owned`/`owned`/`scoped`
    // parameter or an `owned` class-typed return, on the auto-property
    // declaration form (redundant — the auto-getter is implicitly pure), and
    // on the `set` accessor. The pure-body rule set (closed-body, throw
    // carve-out, pure constructors) is enforced in a later slice.
    void checkPureModifiers();
    void checkTypePureModifiers(TypeSymbol* t);

    // §22.15 (v0.202, #2052) "Checking and dispatch" rules 1+2+3:
    //   1. Purity is never dropped — an `override` of a pure member, or a
    //      class member implementing a pure interface member, must be
    //      declared `pure`.
    //   2. Purity may be strengthened — an override MAY declare `pure`
    //      where the base does not (permissive; no diagnostic).
    //   3. Monotone down the chain — an override matches against its
    //      nearest overridden declaration.
    // Rule 1 is the load-bearing diagnostic; rules 2 and 3 fall out of
    // checking each override against its nearest base.
    void checkPureDispatch();
    void checkTypePureDispatch(TypeSymbol* t);

    // §23.2 (v0.214, issue #2088, proposal 0058): `readonly` on a property /
    // indexer / expression-bodied member is REDUNDANT on body-bearing forms
    // (expression-bodied properties, expression-bodied indexers, get-only block
    // forms, block forms declaring a setter, and the expression-bodied
    // properties of choices/enums/extensions — all parse to PropertyDecl with
    // bodyKind ∈ {Expression, Block, isIndexer}). It is admitted only where
    // the SHAPE cannot express read-onlyness: auto-properties (§23.1) and
    // interface properties (§11.1 — whose abstract accessor set is declared,
    // not implemented), where the bodyKind is Auto. The grammar's `readonly?`
    // slot on the body-bearing productions is an over-admission (shared-
    // production policy); this pass performs the semantic rejection spelled
    // out in §23.2.
    void checkReadonlyPropertyForms();
    void checkTypeReadonlyPropertyForms(TypeSymbol* t);
    void checkTypeReadonlyPropertyFormsMember(PropertySymbol* ps);

    // Slice S34 (§12.1): "Fields, constructors, destructors, and static
    // members may not be virtual." A static method or property carrying
    // `virtual` / `abstract` / `override` is rejected.
    void checkStaticNotVirtual();

    void checkTypeStaticNotVirtual(TypeSymbol* t);

    // §11.5 (v0.307, #4719): "The compiler rejects out-of-order modifiers."
    // Per-member slot walk; each modifier's slot is the position it
    // occupies in the canonical sequence
    //   static (async|pure) (abstract|virtual|override|sealed override)
    //   (owned|scoped) readonly
    // Visibility is parsed before the modifier prefix, so it never appears
    // in `MemberSymbol::modifiers`; the walk seeds `prevSlot` at 1 (slot of
    // visibility) and emits one diagnostic per out-of-order member on the
    // first decreasing pair.
    void checkMemberModifierOrder();
    void checkTypeMemberModifierOrder(TypeSymbol* t);

    // §9.2 (v0.297): a record member may not declare `virtual`, `abstract`,
    // or `sealed override` — records are implicitly sealed (§9.6) and have no
    // virtual-dispatch surface of their own. `override` IS admitted on the
    // three Object-slot names `Equals` / `GetHashCode` / `ToString` (the same
    // admission §10.5 cites for enums and §35.2 carries for choices) and is
    // rejected on every other record member, whatever its kind: method,
    // property, or indexer. The rule is at the declaration; the spec carries
    // the inert-modifier rationale for a record (`virtual` etc. would mislead
    // every reader of the declaration).
    void checkRecordMemberModifiers();

    // §9.2 / fix #4643 (v0.298): the inert-annotation rejection for
    // `equality skip` on a static member. Spec line 1419 — mirrors §9.8's
    // inert-annotation rule. The grammar admits the clause on explicit
    // FieldDecl/PositionalField/CaseField/auto-property; sema rejects it
    // on a `static` field (a static field carries no instance storage and
    // never participates in equality, so silently dropping the clause
    // would be the inert-looking-but-load-bearing failure mode §18 warns
    // against). Other reject positions (computed property, method, enum
    // constant, choice case) are caught at parse time or by their own
    // grammar absence; only the static-member arm needs this checker.
    void checkEqualitySkipInert();
    void checkTypeEqualitySkipInert(TypeSymbol* t);

    // Slice S33: a method's body presence must match its kind.
    //  - In a class: a method marked `abstract` must have no body, and
    //    a non-abstract method must have one (§12.5).
    //  - In an interface: methods have no body (§11.2); a body is an
    //    error.
    // Records / enums: treated like classes (their methods are
    // concrete). Operators are always concrete and handled by the
    // parser's body requirement.
    // fix #4101 (§12.5/§23.4, v0.295): the same body-presence rule also
    // covers INDEXERS (`PropertySymbol` where `isIndexer`) — a non-abstract
    // indexer with no accessors/expression body (`PropertyBodyKind::Auto`,
    // which has no legal indexer meaning: an indexer's Auto form has no
    // per-instance storage to address) must be rejected the same way a
    // bodyless non-abstract method is. Interface indexer signatures are
    // excluded from this arm (like interface methods), and — narrow #4111
    // (v0.298) — an enum or choice indexer is excluded too, because
    // checkEnumRestrictions/checkChoiceRestrictions already reject any
    // indexer on those two kinds outright, regardless of body; running
    // this arm on them as well would double-report a bare one.
    // fix #10526 (§11.2, Appendix A.4, v0.361): the §11.2 half of this
    // rule reaches the interface's PROPERTY / INDEXER accessors too — an
    // interface member "has no body" (§11.2), and Appendix A.4's
    // IfaceProperty / IfaceIndexer commentary says the `;`-terminated
    // AccessorBody is "enforced semantically". The grammar over-admits
    // (the interface arm of Parser::parseInterfaceMember shares the class
    // side's parsePropertyAccessor()), so a body parsed and was SILENTLY
    // IGNORED. Read here, per accessor, off each accessor's own
    // `PropertyAccessorBodyKind` — the same raw AST fact the #4110 arm
    // reads — with the interface-METHOD arm's wording reused.
    void checkMethodBodies();

    void checkTypeMethodBodies(TypeSymbol* t);

    // fix #4026 (§12.5, v0.295): an abstract Auto-shorthand property
    // (`abstract property Name: T := expr;`) has no backing storage —
    // `isAbstractPropertyShorthand` (sema/Symbol.hpp) already excludes it
    // from every storage-generating pass — so an initializer on one can
    // never execute. Mirrors checkTypeMethodBodies' "abstract member has
    // no body" posture, one level down: methods reject the combination
    // structurally (a distinct `MethodBodyKind::Abstract`); a property's
    // abstract shorthand shares `PropertyBodyKind::Auto` with a normal
    // auto-property (which legitimately has an initializer), so the
    // rejection has to key on the shorthand predicate instead of the body
    // kind alone.
    void checkAbstractPropertyInitializers();

    void checkTypeAbstractPropertyInitializers(TypeSymbol* t);

    // fix #4110 (§12.5/§23.4, v0.298): the sibling gap #4026 and the
    // indexer body-presence branch of checkTypeMethodBodies (fix #4101)
    // leave open — an `abstract` NAMED property or indexer given an
    // EXPLICIT `=>` expression body, or a Block body whose accessors carry
    // real code (as opposed to every accessor being the bare `;` abstract
    // stub, #4026's own accepted control), compiles clean with the body
    // reached by nothing: dispatch through a base-typed reference always
    // resolves to the most-derived override (§12.1), so an abstract
    // member's own body — if it had one — could never run. Cannot reuse
    // `isAbstractPropertyShorthand` (sema/Symbol.hpp): it is deliberately
    // narrowed to `PropertyBodyKind::Auto` and deliberately excludes
    // indexers (narrow #4037 measured that a naive substitution for the
    // indexer domain silently accepts an illegally-added indexer setter),
    // so this reads the same raw AST facts — bodyKind, the `abstract`
    // modifier, and each accessor's own `PropertyAccessorBodyKind` — the
    // same discipline checkTypeMethodBodies uses for methods.
    void checkAbstractPropertyBodies();

    void checkTypeAbstractPropertyBodies(TypeSymbol* t);

    // Slice S32 (§10.5): an enum may not declare instance fields,
    // constructors, nested types, or indexers, and its methods may not
    // be virtual / abstract / sealed override. `override` is admitted
    // only on the `Object`-virtual replacement trio — `Equals`,
    // `GetHashCode`, `ToString` (§10.5, v0.288, #3837) — and rejected on
    // every other method. Static fields and static methods are
    // permitted (§10.4).
    void checkEnumRestrictions();

    // §35.2 (v0.288, #3837): a choice body's methods are statically
    // dispatched exactly as an enum's are — `virtual`/`abstract`/`sealed
    // override` are rejected outright, and `override` is admitted only on
    // the same `Object`-virtual replacement trio §10.5 admits it on
    // (`Equals`, `GetHashCode`, `ToString`). Unlike checkEnumRestrictions,
    // this does not police choice member KINDS (fields/constructors/nested
    // types) — that admissible-kind enforcement for choices is a separate,
    // pre-existing gap (issue filed) out of this fix's scope.
    void checkChoiceDispatchModifiers();

    // fix #3869 (§35.1 / §35.2, v0.295): the admissible-MEMBER-KIND half
    // checkChoiceDispatchModifiers's own comment (above) deliberately left
    // out of scope. §35.1 states plainly: "Choices cannot have destructors,
    // constructors, instance fields, block-form or storage-backed
    // properties, indexers, or nested types — the same restriction set as
    // enums (§10.5), for the same reasons, plus one: a choice's instance
    // storage IS its cases' payloads, declared in the case list and
    // reachable only through matching." Mirrors checkEnumRestrictions's
    // non-dispatch-modifier member-kind checks (below) rather than
    // inventing a second spelling of the same decision — the dispatch-
    // modifier sub-rule stays checkChoiceDispatchModifiers's job so this
    // function does not double-report it.
    void checkChoiceRestrictions();

    // fix #4115 (§22.16, Appendix A preamble "Shared-production
    // over-admissions" index, v0.298): an `invariant` member is not modeled
    // as a `Symbol` subclass at all (it lives only in
    // `TypeSymbol::invariantContracts`, a side-table `ModuleLoader`
    // populates for imported types), so neither checkEnumRestrictions's nor
    // checkChoiceRestrictions's `t->members` walk (above) can see one. This
    // reads the raw AST member list (`t->decl`) directly, for both kinds at
    // once, and rejects any `ast::InvariantDecl` it finds — §22.16 scopes
    // invariant members to class bodies.
    void checkEnumChoiceInvariantMembers();

    // fix #4186 (§22.16, Appendix A.4 `InvariantDecl` production comment,
    // v0.298): same gap as checkEnumChoiceInvariantMembers just above, for
    // the two other shapes A.4's `InvariantDecl` comment names — a RECORD
    // body and a `static class` body. Reads the raw AST member list
    // directly for the same reason (an `invariant` member is not a
    // `Symbol` subclass, so `t->members` cannot see one).
    void checkRecordAndStaticClassInvariantMembers();

    // §14.2 (#746): a type parameter may not carry contradictory constraints
    // (e.g. both `class` and `value`). Checked once per generic declaration
    // (type + method `where` clauses), independent of instantiation.
    void checkGenericConstraintConsistency();

    // fix #10636 (§14.2, §26.4, Appendix A.3, v0.361): a `where` clause names
    // a type parameter of the declaration it is written on. A clause naming
    // any other identifier constrains nothing and is rejected at the
    // declaration, with the ordinary unresolved-name error (#6585's ruling).
    void checkGenericConstraintTargets();

    // Slice S30 (§22.12): a `const` declaration requires a primitive
    // value type or `string`. Object, named types, arrays, functions,
    // and unit are rejected. Only the explicit-ascription case is
    // checked here; type-inferred consts (and the compile-time-constant
    // requirement on the value) are deferred.
    void checkConstTypes();

    void checkTypeConsts(TypeSymbol* t);

    // Slice S28 (§13.6): a property/indexer accessor's explicit
    // visibility must be more restrictive than the property's overall
    // visibility; an accessor that is *less* restrictive is a compile
    // error. Restrictiveness rank: public(3) > internal/protected(2) >
    // private(1). `internal` and `protected` are incomparable (same
    // rank), so we only flag a strictly-less-restrictive accessor.
    static int visRank(ast::Visibility v);

    void checkAccessorVisibility();

    void checkTypeAccessorVisibility(TypeSymbol* t);

    // Slice S24 (§2.3): generic arity of the always-available built-in
    // type names. kNotBuiltin means "not a built-in"; kBuiltinTaskLike
    // marks `Task`, which is valid both bare (`Task`) and unary
    // (`Task<T>`). `Object` is handled earlier as a primitive.
    static constexpr int kNotBuiltin = -1;
    static constexpr int kBuiltinTaskLike = -2;
    static int builtinTypeArity(std::string_view n);

    // Slice S23 (§9.7): a record may not have a destructor, an `owned`
    // field, an inline-array field whose slots carry the `owned`
    // marker, or implement `IDisposable`. Records have copy semantics
    // only and never own a resource.
    void checkRecordRestrictions();

    // fix #4702 (§9.3 "Combined form" / §9.9, v0.307): a record declaring
    // positional fields whose BODY declares a constructor carrying a
    // `requires`/`ensures` contract clause (§9.9's constructor-only
    // trigger, which the auto-generated primary constructor can never
    // satisfy — `RecordDecl` admits no clause on it, Appendix A.3) is a
    // compile error at the declared constructor. §9.3 states a SECOND
    // disqualifier (same parameter list as the primary) this function does
    // NOT implement — see its definition's comment (TypeResolution.cpp) for
    // the spec-vs-existing-test conflict that blocks it (issue #4702). Lives
    // here rather than alongside checkRecordRestrictions (§9.7, a disjoint
    // rule set) because it is implemented in this TU (see the call site in
    // `run()`).
    void checkRecordCombinedFormContractClauseConstructors();

    // #2208 (§35.1, v0.226): a choice may not transitively contain itself
    // through value-typed components (case payloads, including payload records
    // and nested/nullable/inline forms). The walker is recordValueContainsSelf;
    // this function fires the diagnostic on the choice when the walker reports
    // back to the choice itself (the record-side diagnostic fires separately
    // from checkRecordRestrictions when the cycle is reachable from a record).
    void checkChoiceSelfContainment();

    // §9.8 (issue #550): records and enums that declare `: ISerializable` or
    // `: IDeserializable` must satisfy the synthesis-eligibility rule.  Types
    // that declare the conformance but are ineligible (ineligible component
    // type, no hand-written Serialize/Deserialize) are a compile error at the
    // conformance declaration.  (Classes are NOT checked here — see the
    // PUBLIC checkClassSerializationEligibilityLate() above — but the
    // PRE-PASS at the top of this function's definition still synthesizes
    // each class's `serializedClass` tree/graph shape from field types,
    // because ExprTypecheck's `.Serialize()`/`.Deserialize()` call
    // resolution depends on that shape already being set.)
    void checkSerializationEligibility();

    // §9.8 (v0.376): the ONE place a `serialized` clause is validated —
    // against the member it is attached to and the type that member belongs
    // to. The clause's rules (the inert-clause rule, the non-empty-rename
    // rule, the defaultability rule for `skip` / `optional`, the
    // rename-only forms on an enum constant and a choice case, the
    // `$`-reservation, and the serialized-name uniqueness rule) were
    // previously stated per-kind — each at the sites that happened to
    // implement it, and NOWHERE for the rest. They are stated once, here.
    void checkSerializedClauseValidity();

    // Slice S22 (§13.2): a top-level type may be `public` or `internal`
    // (the latter is also the default when no visibility keyword is
    // written). `protected` and `private` are rejected — there is no
    // enclosing class for `protected` and no file-scope concept for
    // `private`.
    void checkTopLevelVisibility();

    // Slice S19: the overload-distinguishing form of a parameter
    // modifier (§22.6, v0.338). `owned` on a parameter carries its own key
    // so the owned-vs-plain pair is recognised; it never distinguishes
    // overloads and clashes (§11.3). `scoped` never distinguishes (no
    // call-site marker, §28.14) and collapses to the plain form. `out owned`
    // collapses to `out`.
    static std::string_view overloadModifier(std::string_view mod);

    // Slice S19 (§22.6): within a type, two same-named methods (or two
    // constructors) may not have signatures that are indistinguishable
    // under overload resolution — same parameter count, the same
    // overload-modifier on each parameter, and structurally equal
    // parameter types. Conservatively skips a pair when any parameter
    // type fails to resolve.
    void checkOverloadSignatures();

    void checkTypeOverloads(TypeSymbol* t);

    // §11.3 / §14.5 (v0.314, #5364/#5394): the overload-indistinguishability
    // predicate.  `aGenericParams` / `bGenericParams` are the method's own type
    // parameter lists (empty for constructors and indexers); when both are
    // non-empty with equal size, bare type parameters at corresponding
    // parameter positions are compared by their POSITION in the generic list,
    // not by `typeRefEqual` (which has no position concept and equates all
    // bare type parameters with `declaration == nullptr`).
    bool signaturesIndistinguishable(
        const std::vector<Symbol*>& a,
        const std::vector<Symbol*>& b,
        const std::vector<Symbol*>& aGenericParams = {},
        const std::vector<Symbol*>& bGenericParams = {});


    // Slice S17 (§11.7): `abstract` and `static` are mutually exclusive;
    // `sealed` and `static` are mutually exclusive. v0.242 (#3052): the
    // `sealed abstract` PAIR is rejected too — the closed abstract class is
    // spelled `closed`, which combines with none of `abstract`/`sealed`/
    // `static` and appears only on a class.
    void checkClassModifierCombinations();
    void checkTypeModifierCombinations(TypeSymbol* t);
    // fix #3100 (§19.6 / §11.7, v0.254): a `closed` class's cross-module
    // exhaustiveness guarantee (§19.6 last sentence) depends on the COMPLETE
    // leaf set being visible at the importer, but `internal` classes are
    // NOT exported (ModuleMetadataBuilder.cpp:2112, "§13.2 internal types
    // not exported"). A `closed` root with a non-public concrete subclass
    // therefore has an importer-invisible leaf, and the importer's
    // `caseArmsExhaustive` walk proves exhaustiveness against an
    // incomplete leaf set — silent wrong behavior at runtime (a `case` the
    // static proof accepts but whose runtime can dispatch to a leaf no arm
    // names, raising MatchFailureException). Reject at the declaration
    // site so the dependent module does not produce an artifact whose
    // cross-module guarantee is unsound, and so the importer sees a
    // closed root only over a leaf set it can read.
    void checkClosedHierarchyLeafVisibility();

    // Slice S16 (§11.7): a class declared `static` may contain only
    // static members — no instance fields, methods, properties,
    // indexers, instance constructors, destructors, or owned fields.
    // A static constructor, static members, class-level consts (which
    // are implicitly static), and nested types are permitted.
    void checkStaticClassMembers();
    // §11.7 (static class inheritance — `static class X: Base` /
    // `static class X: IFoo` are rejected): a static class may not be
    // inherited from another class and does not implement interfaces.
    // The parser admits any `Modifier*` set and any `:`-list of base
    // types per A.3 / A.4; sema rejects the static-class+base-shape
    // combination here.
    void checkStaticClassInheritance();
    // §31.4 *Who may conform* (v0.360, #8416): only an `Exception`-derived
    // class outside the `OperationCanceledException` tree may list the
    // failure marker `IFailure`, or an interface extending it; an interface
    // may extend it. Reported at the declaration.
    void checkFailureMarkerConformance();
    void checkStaticIndexers();  // §23.5: static indexers are not supported
    // fix #2758 (§23.5, v0.241): "Indexer parameters may not declare default
    // values" — the declaration-side premise of the positional-only index-
    // argument rule (A.4 IndexerDecl records the ParamList over-admission).
    void checkIndexerParamDefaults();
    // §23.4 / §1.6: an indexer's `end` clause may not carry an identifier label
    // — an indexer has no name to reference.
    void checkIndexerEndLabel();
    // §23.5: `ref` and `out` parameters are not allowed in indexer parameter
    // lists.
    void checkIndexerRefOutParams();
    // §22.3 (v0.338, #5566): a `ref` parameter (method, constructor, interface
    // member, or function-type slot) may not be declared at a move-only value
    // type. Runs after every member type and choice classification resolves.
    void checkRefParamMoveOnlyDeclarations();
    // §23.5 (v0.361, #8955): a property or indexer whose declared type is a
    // move-only value type (§15.3) is not admitted. Runs right after
    // checkRefParamMoveOnlyDeclarations, for the same reason: a choice's
    // classification needs every member type resolved.
    void checkMoveOnlyPropertyDeclarations();
    // §22.3 (v0.338, #5986): a function type's `ref` slot at a move-only value
    // type, at every position the function type is written (see
    // refSlotFunctionSites_). Runs right after checkRefParamMoveOnlyDeclarations.
    void checkRefSlotFunctionTypes();
    // fix #4494 (§22.5 "Defaults and modifiers", v0.306): "Every parameter
    // after the first defaulted parameter must itself have a default." Runs
    // over every LOCAL formal list that admits a default, reading the rule's
    // two facts through `sema::FormalsView` — the same view the §22.5 binder
    // runs on. See the definition in TypeResolution_Checks.cpp for what it
    // covers and what it deliberately does not.
    void checkParamDefaultOrdering();
    void checkParamListDefaultOrdering(sema::FormalsView params,
                                       const std::vector<SourceLocation>& locs,
                                       const std::string& what,
                                       SourceLocation fallback);

    // §22.12 rules 2 and 4 (v0.163, #1363): statics-and-domains enforcement.
    //   Rule 2: a mutable (non-readonly, non-const) static field or static
    //     auto-property whose resolved type is a user-declared class or
    //     interface is a compile error unless the type is in the compiler-known
    //     internally-synchronized set (Mutex, Semaphore, Atomic<T>,
    //     AtomicInteger<T>, Channel<T>, ChannelSender<T>).
    //   Rule 4: a static readonly field/auto-property of user-declared class or
    //     interface type emits a declaration-site warning unless the type is in
    //     the synchronized set.
    //   Primitive value types, string, enums, and records are not checked here
    //   (Rule 3 makes them unrestricted; the Rule 2 extension to primitive
    //   value types is tracked as #1363-followup).
    void checkStaticFieldDomains();
    void checkTypeStaticFieldDomains(TypeSymbol* t);
    void checkOperatorGroups();  // §25.2: comparison/equality operator groups
    // §8.3 (#1193): a type overriding `Equals` must also override `GetHashCode`.
    void checkEqualsHashCodePairing();
    // §8.3 (v0.340, proposal 0196, #6725): the Object-slot `Equals` declares
    // no default value, on a class in either spelling and on every value kind.
    void checkObjectSlotEqualsDefault();
    // §25.2 (v0.158, #1338): a record/enum that overloads `=`/`<>` with BOTH
    // operands of the declaring type must also declare `Equals(T)` and
    // `override GetHashCode`.  Heterogeneous-operand overloads are exempt.
    void checkEqualityCoDeclaration();
    // §3.6 / §8.3 (v0.158, #1338): every recorded `Dictionary<K,V>` /
    // `OwningDictionary<K,V>` key (K) and `Set<T>` / `OwningSet<T>` element (T)
    // must be hashable (§3.6 rule 2, at the instantiation site).
    void checkHashContainerKeys();
    // §28.11 / §15.3 (#3775): every recorded element-category slot (see
    // moveOnlyElementSites_) must not be a move-only value type — the
    // element-slot-policy table's move-only row is "rejected at
    // instantiation" for both collection families (§3.6 rule 2, at the
    // instantiation site). Modelled on checkHashContainerKeys's two-pass
    // shape immediately above.
    void checkElementCategoryInstantiations();
    // §14.4 (#3794): every recorded OwningBuffer<T>/Span<T>/ReadOnlySpan<T>
    // element slot (see owningBufferSpanMoveOnlySites_) must not be a move-only
    // value type. The §14.4 OwningBuffer/Span/ReadOnlySpan exception admits
    // value-typed T in general (unlike a plain §28.11 collection), but still
    // rejects the §15.3 move-only kinds — owning inline arrays and owning-
    // classified choices (§35.4). Modelled two-pass on
    // checkElementCategoryInstantiations / checkHashContainerKeys: a choice's
    // classification needs its case payloads resolved, which may postdate this
    // site, and bare generic parameters of the enclosing type are re-checked
    // against each instantiation of the enclosing type. Filed separately
    // (#3794) rather than folded into #3775 because the diagnostic cites §14.4
    // rather than §28.11 — different rule, different message.
    void checkOwningBufferSpanMoveOnlyInstantiations();
    // stdlib §4.2 / spec §14.4 (#1327/#1463/#2713): the single authoritative
    // predicate for "may this type be an owning collection's element?".  Returns
    // an empty string when `el` is admissible (a class or interface type, or an
    // unresolved generic parameter — see below), otherwise a noun phrase naming
    // the structural reason, for the §3.6-rule-2 diagnostic.
    //
    // An unresolved generic parameter (Kind::Named, declaration == nullptr, a
    // name that is not a value builtin) returns "" — admissible — because no
    // concrete type is known at the declaration site.  That is exactly why the
    // per-instantiation sweep below exists: it re-runs this same predicate on
    // the concrete binding.  Both callers share this one function so the
    // declaration-site and instantiation-site answers cannot diverge (the #1463
    // name-list-skew lesson).
    static std::string owningElementBadDesc(const TypeRef* el);
    // True iff `bound` is a BARE generic-parameter binding — a single-part
    // Named ref with no declaration that names neither a primitive nor a
    // builtin. Hoisted from checkDeferredNestedConstraints' local lambda
    // (#2111) so that pass and the #2713 owning-element closure share ONE
    // definition of "this binding is itself a type parameter"; two copies of
    // this predicate is precisely the skew #1463 was about.
    static bool isBareGenericParamBinding(const TypeRef* bound,
                                          const ast::Type* boundAst);
    // fix #2742 (§3.6 rule 2 / §14.1, v0.306) — the #2713 MISATTRIBUTION
    // guard, as ONE predicate instead of three hand-inlined copies.
    //
    // Every deferred per-instantiation obligation is recorded as a bare
    // parameter NAME plus `currentOuterType_`, and re-read in a Pass 2 that
    // resolves that name against the ENCLOSING TYPE's `genericParams` and
    // walks `instantiations_`. A generic METHOD may declare a type parameter
    // that SHADOWS one of the enclosing type's — `class Box<T>` with
    // `method M<T>()` — and nothing forbids it: Appendix A.3's
    // `GenericParam ::= Variance? Identifier` imposes no uniqueness, and
    // there is no shadowing diagnostic in sema or the parser. Inside such a
    // method the name denotes the METHOD's parameter, whose bindings
    // `instantiations_` knows nothing about, so recording the site validates
    // the method's `T` against the TYPE's — a different binding entirely.
    //
    // A method parameter that does NOT shadow is skipped by the same test,
    // which is correct for the same reason (generic-method bindings are not
    // in `instantiations_` at all); that residual is #2736(a).
    //
    // Returns true when `name` is bound by the generic method currently being
    // resolved, i.e. "do NOT record this site". False outside a method
    // signature/body, and false for a method that declares no type parameters.
    bool nameBoundByCurrentMethod(std::string_view name) const;
    // stdlib §4.2 / spec §14.4 / §3.6 rule 2 (#2713): Pass 2 for the owning-
    // collection element check.  The declaration-site check in resolveType()
    // admits a bare generic parameter; this walks the recorded instantiations of
    // the enclosing generic type and re-checks the concrete binding, reporting
    // at the instantiation site per §3.6 rule 2.
    void checkOwningElementInstantiations();

    // §36.6 *`Task`-family substitutions are excluded from bare-parameter
    // function slots* / §3.6 rule 2 (fix #11099): the generic-TYPE half of
    // the rule, at the INSTANTIATION site.  Walks the recorded instantiations
    // of every generic type and refuses the one whose member parameter
    // carries a function type whose return slot is a bare type parameter the
    // instantiation binds to a `Task`-family type.  The generic-METHOD half
    // (the call site) asks the SAME predicate — `sema::taskFamilyBare-
    // ParameterSlot`, sema/TaskFamilySlot.hpp — so the two sites cannot
    // disagree.
    void checkTaskFamilyBareParameterSlots();

    // stdlib §4.19 / spec §3.6 rule 2 (#9238) — the recorder for the
    // `FrozenArray<T>` element-type restriction.
    //
    // `recordFrozenArrayElementSite` is called by the two spellings that can
    // name `FrozenArray<T>` over an element still open at the declaration (the
    // TYPE position in resolveNamed and the factory-call position in
    // resolveTypesInExpr's IdentifierExpr arm). It PUBLISHES the element with
    // the declarations whose instantiations may decide it — the enclosing
    // generic TYPE, the enclosing generic METHOD and a generic extension
    // block's parameters (§26.4) — on the SemaContext, for the ONE ExprTC
    // pass that discharges it (fix #10892/#10893/#10894: the Resolver's own
    // Pass 2 is gone, and the ExprTC pass reads the generic type's
    // instantiation sites from the table the Resolver publishes).
    void recordFrozenArrayElementSite(const TypeRef* el);

    // stdlib §4.19 / spec §3.6 rule 2 (#9238) — the FACTORY-CALL position of
    // the `FrozenArray<T>` element-type restriction.
    //
    // `FrozenArray<T>.From(…)` spells the type on an `ast::IdentifierExpr`'s
    // `typeArgs`, NOT as an `ast::Type` node, so `resolveNamed` is never
    // reached for it (the same obstacle #4582 records for the generic-type
    // static receiver) — the check needs its own site.
    //
    // A USER-declared `class FrozenArray<T>` wins the bare name (§2.2), so
    // the built-in's restriction does not apply to it: the scope lookup
    // decides, exactly as `recordStaticReceiverInstantiation` does.
    void checkFrozenArrayFactoryReceiver(const ast::IdentifierExpr& id,
                                         Scope* scope);

    // §15.1.1 / §3.6 rule 2 (fix #4678) — Pass 2 for the OWNING-INLINE-ARRAY
    // element check, the `[N owned]T` sibling of checkOwningElementInstantiations
    // above. The declaration-site check in resolveType() admits a bare generic
    // parameter (`[4 owned]T` inside `class Pool<T>`) provisionally; this walks
    // the recorded instantiations of the enclosing generic type (Pool<string>)
    // and re-checks the concrete binding, reporting at the instantiation site
    // per §3.6 rule 2. Defined in TypeResolution_Names.cpp (not
    // TypeResolution_Checks.cpp) alongside its recorder — see
    // owningInlineArrayElementSites_ below for why a parallel struct/pass
    // rather than reusing OwningElementSite/checkOwningElementInstantiations.
    void checkOwningInlineArrayElementInstantiations();

    // stdlib §4.2 / spec §14.4 / §3.6 rule 2 (fix #2735) — the CROSS-MODULE
    // half of the recorder above. `owningElementSites_` is populated while
    // resolving THIS compilation's own type bodies, so an IMPORTED generic
    // (which has no AST here at all) never got a site and Pass 2 had nothing
    // to walk. This synthesizes the missing sites from `tsym`'s reconstructed
    // member surface — the #3147 channel, no new module metadata — so Pass 2
    // answers the cross-module case with the SAME predicate and diagnostic.
    // Scanned once per imported TypeSymbol (importedOwningElementScanned_).
    // `site` is the ast::Type node that spelled the instantiation, or null
    // when the spelling has none (fix #4582's static-member-access receiver).
    // It is stored into `OwningElementSite::site`, which no consumer reads —
    // Pass 2 keys on (container, paramName, enclosingType) — so a null is
    // behaviour-neutral.
    void recordImportedOwningElementObligations(TypeSymbol* tsym,
                                                const ast::Type* site);

    // fix #4582 (§3.6 rule 2 / §14.4 / §28.5, v0.306) — THE one place a
    // concrete generic-type instantiation becomes visible to the §3.6 rule-2
    // Pass-2 family. Called from `resolveNamed` for every type-position
    // spelling (typed local, field, parameter, return type, `new`) and from
    // `recordStaticReceiverInstantiation` for the static-member-access
    // receiver `G<Arg>.M(…)`, which has no ast::Type node at all. Doing this
    // ONCE is deliberate: `instantiations_` is read by eight independent
    // checks, so a spelling that does not record here is silently exempt from
    // all seven (the #4582 defect) and patching them one at a time is how
    // that family acquired its holes.
    void recordGenericInstantiation(
        TypeSymbol* tsym, const std::vector<TypeRef*>& argRefs,
        const std::vector<const ast::Type*>& argAsts,
        const ast::Type* siteType, const void* siteKey, SourceLocation loc);

    // fix #11440 (§14.1 / §14.2 / §2.2 / §2.7 rule 2, v0.377) — THE
    // instantiation site of a generic TYPE, in ONE place.
    //
    // §14.2 puts the `where`-constraint check at the INSTANTIATION SITE
    // ("The diagnostic is at the instantiation site, naming the class and the
    // constraint"), and §2.2's rule / §2.7 rule 2 make a QUALIFIED spelling
    // (`Lib.Box<int>`, `L.Box<int>`) the SAME reference as the BARE one
    // ("a qualified name denotes the same entity as the bare one") — so the
    // site work is asked at both spellings, or at neither.
    //
    // This helper asks exactly what the BARE spelling asks:
    // `checkGenericConstraints` (the §14.2 constraint check, which needs this
    // `ast::Type` node). Nothing else lives here: no second copy of the
    // §14.2 rule, and no spelling of one reference that can disagree with
    // another.
    //
    // The RECORDING (fix #4582's one shared recorder) is NOT made here: it
    // stays with the BARE spelling's own site work, and the QUALIFIED
    // spelling's recording is fix #11099's follow-up (commit 465579288,
    // which is ALREADY in this tree, in the module-prefix arm) — so this
    // helper cannot duplicate it.
    //
    // MEASURED (fix #11440): with `public class Box<T> where T: IThing` in an
    // imported module `Lib`, the importer's `new Lib.Box<int>()` was ADMITTED
    // with no diagnostic at any severity, while the very same instantiation
    // spelled BARE (`new Box<int>()`, under `import Lib;`) and the very same
    // class declared in the importing module were both REFUSED with §14.2's
    // diagnostic.
    //
    // The arity guard is the BARE spelling's: a reference whose type-argument
    // count does not match the declaration's parameter count is diagnosed as
    // an arity error elsewhere, and re-checking a misaligned argument list
    // would only add noise (§14.1).
    void checkInstantiationSite(const ast::Type& t, TypeSymbol* tsym,
                                const std::vector<TypeRef*>& argRefs,
                                Scope* scope);

    // fix #4582: record the instantiation a static-member-access receiver
    // spells (`Fac<string>.Make(…)`). Runs from the `resolveTypesInExpr`
    // body walk — i.e. inside `resolveTopDecl`, which strictly precedes every
    // Pass-2 check in `Resolver::run` — so the record is visible to all of
    // them, which a record made from ExprTypecheck (where the §14.2 use-site
    // constraint check lives, #3160/#4465) could never be.
    void recordStaticReceiverInstantiation(const ast::IdentifierExpr& id,
                                           Scope* scope);

    // fix #7164 (§14.1 / §2.2 / §2.3 / Appendix C.1, v0.343): the §14.1
    // arity rule at an EXPRESSION-position type reference. The TYPE
    // position enforces it (resolveNamed's "Generic-arity check"); the
    // expression position never reached that check, because an
    // IdentifierExpr carrying type arguments (`Box<int>.Make(…)`,
    // `var v := Box<int>;`) is not an `ast::Type` node — so `resolveNamed`
    // was never called for it. Method, not free function, because the
    // §2.2 arity SELECTION it consults reads this Resolver's
    // `importedByArity_` table and its `builtinTypeArity` table — the same
    // two tables `resolveNamed` applies the selection with, so the two
    // positions cannot disagree about the same reference.
    void checkExprTypeRefArity(const ast::IdentifierExpr& id, Scope* scope);

    // fix #2911 + fix #2962 (§17.4 / §3.6 rule 2, v0.241): Pass 2 for the
    // degenerate-`as`-target rule at a TYPE-level generic parameter. The
    // declaration-site check in ExprTypecheck admits `o as T` inside the
    // generic body (T is a placeholder there); this walks the recorded
    // instantiations of the enclosing generic and re-checks the concrete
    // binding, reporting at the instantiation site. Modelled on
    // checkOwningElementInstantiations above and asking the SAME shared
    // predicate the direct check asks (degenerateAsTargetReason).
    void checkAsTargetInstantiations();

    // §22.12 rule 3/4 (v0.262, #3272): classify a concrete substitution at
    // the instantiation site for a `static readonly` bare-parameter
    // declaration, emitting the diagnostic per §3.6 rule 2's pattern. The
    // dispatch is rule 3 (immutable content → silent), rule 4 (class-typed
    // warning, suppressed for the warning-suppression set), and the
    // residual paragraph's per-instantiation cases (interface / function →
    // warning explicitly; owning-choice → rejection; owning-inline-array
    // → warning). Method rather than free function because it needs
    // Resolver's diagnostic stream (the ctx_ member is private).
    void classifyStaticReadonlySubstitution(
        const TypeRef* rt, std::string_view paramName,
        std::string_view memberName, bool isField,
        SourceLocation declLoc, std::string_view enclosingTypeName);

    // §22.12 rule 3/4 (v0.262, #3272): pass 2 for the `static readonly`
    // bare-parameter classification. The declaration-site check in
    // checkTypeStaticFieldDomains records each static readonly field/
    // auto-property whose declared type is a bare parameter of the
    // enclosing TYPE; this walks the recorded instantiations and applies
    // rule 3 (immutable content → clean), rule 4 (class type → warning,
    // suppressed for the suppression set), or the residual paragraph's
    // per-instantiation cases (interface, function, borrow-bearing record,
    // holds-borrows choice, owning choice → rejection, owning-inline-array
    // → default warning). The diagnostic lands at the instantiation site
    // per §3.6 rule 2.
    void checkStaticReadonlyBareTInstantiations();

    // §14.6 (v0.262, #3271): expanding in-SCC instantiation edges are a
    // compile error at the declaration holding the edge. Walks the
    // instantiations_ record (one edge per generic-type instantiation
    // resolved in the program), builds the instantiation-request graph over
    // generic-type nodes, computes strongly-connected components, and
    // rejects every in-SCC edge whose substitution is neither a bare
    // in-scope parameter of the source declaration nor a closed type (the
    // §14.6 per-edge condition). The diagnostic names the cycle and the
    // growing argument and lands at the declaration holding the edge.
    void checkExpandingInstantiationEdges();

    // §14.6 (v0.262, #3271), generic-MEMBER half: the same per-edge condition
    // applied to a generic member's SELF-edge — a call inside `M<T>`'s body
    // spelling `M<Pair<T, T>>(…)`. `instantiations_` models generic TYPE nodes
    // only, so this edge class is invisible to
    // checkExpandingInstantiationEdges above; it is recorded separately in
    // genericMemberEdges_ and verdicted here against the SAME
    // substitutionIsAdmitted predicate, so the two halves cannot drift apart.
    void checkExpandingGenericMemberEdges();

    // §14.6 (v0.262, #3271): record `call` into genericMemberEdges_ when its
    // callee spells the enclosing generic method's own name with explicit type
    // arguments (`M<…>(…)`, `this.M<…>(…)`, `C.M<…>(…)`). No-op outside a
    // generic method body and for every other callee shape.
    void recordGenericMemberSelfEdge(const ast::CallExpr& call, Scope* scope);
    // fix #5045 (§14.6, v0.307): overload for NullCondCallExpr's callee,
    // which is a NullCondMemberExpr (not wrapped in a CallExpr).
    void recordGenericMemberSelfEdge(const ast::NullCondMemberExpr& ncm, Scope* scope);

    // fix #5082 (§14.6, v0.307): shared receiver-type resolver for the two
    // overloads above — a §14.6 self-edge's RECEIVER (the expression the
    // `.member<...>` / `?.member<...>` is accessed on) is `this`, the
    // enclosing type's own name, a local/parameter of the enclosing type, or
    // a field-access chain (`this.a.b`) whose FINAL link's declared type is
    // the enclosing type. Before this fix each of the three recording sites
    // (the `.` form, the `?.` form nested in a CallExpr, and the standalone
    // `?.` overload) re-implemented its own subset of this check, so a
    // variable receiver was found only via `currentMethodDecl_->params` in
    // the `?.` arms (#5082's title) and a field-chain receiver was rejected
    // outright everywhere (the field half of #5082). Returns nullptr when
    // the receiver's type cannot be resolved to the enclosing type, in which
    // case the caller declines to record an edge (under-recording is a
    // documented residual, per the "Recording is deliberately generous"
    // comment on recordGenericMemberSelfEdge — an OVER-recorded edge is the
    // one that must never happen: it would make an unrelated same-named
    // member's call a false self-loop and over-reject the enclosing method).
    TypeSymbol* resolveGenericSelfEdgeReceiverType(const ast::Expr& recv,
                                                    Scope* scope);

    void checkStaticClassMember(TypeSymbol* t, Symbol* m);

    // Slice S14: within one type, two members that aren't both
    // overloadable cannot share a name. Methods and constructors are
    // overloadable (same name, different signature is fine); fields,
    // properties, events, constants, and nested types are not. A
    // collision between a non-overloadable member and ANY other member
    // of the same name is an error.
    void checkDuplicateMembers();

    // §11.3 / §13.2 (#747 R42): two top-level types in one module may not share
    // a name (the member/nested clash rule extended to the module namespace).
    void checkDuplicateTopLevelTypes();

    // #594 (§28.2): user code may not declare a method named `Dispose()` on
    // a class or record. The compiler synthesises `Dispose()` from the
    // `destructor` (§28.4); a user-declared `Dispose()` is never called by
    // the ownership machinery and silently traps.
    void checkUserDeclaredDispose();

    // fix #3032 (§15.4.1, v0.262): a type declaring a static
    // `FromCollectionLiteral` whose carrier is a recognized form
    // (`ReadOnlySpan<T>` or `owned OwningArray<T>`) must be `public` and must
    // return `owned C<T>` at the enclosing type's own arity; declaring both
    // carriers on the same type is a compile error. These are declaration-
    // site diagnostics — they fire on the method's own declaration so the
    // user is told the right thing (their factory's modifier or return type
    // is wrong, not their target type). Out of scope: the "declared directly
    // on the collection type" conjunct already holds structurally
    // (`TypeSymbol::members` carries only directly-declared members), and
    // the `static` conjunct is already enforced by the recognition predicate
    // `isCollectionLiteralAdmissibleTarget` (ExprTypecheck_Calls.cpp).
    void checkCollectionLiteralFactoryConjuncts();

    static bool isOverloadable(Symbol* m);

    void checkTypeDuplicates(TypeSymbol* t);

    // fix #4444 (§35.1, v0.302): walk a Choice's cases and reject any case
    // whose name is `Equals`/`GetHashCode`/`ToString`. The reservation holds
    // on every classification, independent of whether a member of that name
    // is declared (the §35.7 remedy is to *declare* the member — only choices
    // that need it can land on the name; keying on synthesis would reintroduce
    // the defect). The duplicate-walk above already covers DECLARED-vs-CASE
    // collisions (§11.3 / choice-cases-count-as-members); this reservation is
    // its §35.1 sibling.
    void checkChoiceCaseReservedNames(const TypeSymbol* t);

    // Slice S12: DFS over baseTypes; if we revisit a node already in
    // the current path, report a cycle anchored at the offending
    // TypeSymbol. Each cycle is reported once (at its smallest entry).
    // Returns true if any cycle was found.
    bool checkInheritanceCycles();

    // Slice S13: is this method member abstract? A method is abstract
    // when its parent is an interface (interface methods are implicitly
    // abstract), when it carries the `abstract` modifier, or when its
    // MethodDecl has an Abstract body.
    static bool hasMod(MemberSymbol* m, std::string_view want);

    // #1272 / #2208 (§9 + §35.1, v0.226): true when the value-type `start`
    // transitively contains itself BY VALUE (a self-referential value type has
    // infinite inline size and cannot be laid out). Walks the value-containment
    // graph from `cur` — record instance fields, choice case payloads, and
    // inline-array elements of either — unwrapping nullable (`T?` for a value
    // type is still inline, §9) and inline-array wrappers. A class/interface
    // component is a heap reference and breaks the cycle; a bare generic type
    // parameter is opaque and conservatively ignored. `seen` guards against
    // unbounded recursion through unrelated cycles and terminates the walk on
    // the cycle itself on malformed recursive graphs (record↔choice, mutual
    // records, mutual choices, etc.). When `recordsAllowed` is false, records
    // are treated as cycle-breakers — the choice-side check uses this to fire
    // only on purely choice↔choice cycles, leaving record↔choice cycles to the
    // record-side diagnostic (no duplicate firing on a single malformed graph).
    // A recursive structure must use a class (heap reference) at the cycle's
    // break point.
    bool recordValueContainsSelf(TypeSymbol* start, TypeSymbol* cur,
                                 std::unordered_set<TypeSymbol*>& seen,
                                 bool recordsAllowed = true);

    // Slice S15: a base member is overridable when it is `virtual`,
    // `abstract`, or `override` — but not `sealed override` (which
    // seals it against further overriding, §12.4).
    static bool baseMemberOverridable(MemberSymbol* m);

    // Slice S20 (§12.1): an override must match the base member's
    // visibility, return type, parameter types, and parameter modifiers
    // exactly. Parameter modifiers that must match: ref, out, owned.
    // Return modifier that must match: owned. Only methods are handled
    // here (property/indexer override-match is a later slice). When the
    // base member of the same name is itself an overload set, this
    // matches against the single representative S15 recorded — refining
    // to overload-aware matching awaits the overload-resolution slice.
    // §12.1 / §14: when a derived class overrides a method from a generic
    // base class (e.g. `class Box : Container<int>`), the base method's
    // type references use the generic param (T). Apply the substitution
    // T→int before comparing against the override's concrete types.
    // Returns the substituted TypeRef if `tr` is a generic param that
    // appears in `genericSubst`, otherwise returns `tr` unchanged.
    TypeRef* applyGenericSubst(
        TypeRef* tr,
        const std::unordered_map<std::string_view, TypeRef*>& genericSubst);

    // fix #4188 (§27.8, v0.298): a GENERIC alias's cached underlying TypeRef
    // (`aliasDecl->aliasedType`, resolved ONCE against a throwaway scope that
    // binds the alias's own parameters to nullptr markers — see
    // resolveTopDecl's TypeAlias arm) still carries those parameters
    // UNBOUND. `applyGenericSubst` above only substitutes a TOP-LEVEL bare
    // parameter reference, which is not enough here: §27.8's own example
    // (`type Lookup<K, V> := Dictionary<K, Array<V>>`) buries the
    // parameters INSIDE the underlying type's own generic-argument tree.
    // Recursively substitute every bare occurrence of a name bound in
    // `subst` (Named leaf, InlineArray element, Function param/return, and
    // any depth of nested Named genericArgs) and return a FRESH TypeRef
    // whenever anything beneath `tr` changed — the alias's cached
    // `underlying` TypeRef is shared by every reference site of the alias
    // and must never be mutated in place. Returns `tr` unchanged (no
    // allocation) when nothing beneath it needs substitution, which also
    // covers a non-generic alias (`subst` empty).
    //
    // `useLoc` is the ALIAS REFERENCE SITE's own source location (e.g. the
    // `Nested<[1]string>` mention, not the alias's `type Nested<T> := [1]T`
    // declaration) — threaded through every recursive call so the §15.1
    // re-validation below (send-back for fix #4280) can report at the
    // location that actually produces the illegal shape.
    TypeRef* substituteAliasGenericArgs(
        TypeRef* tr,
        const std::unordered_map<std::string_view, TypeRef*>& subst,
        SourceLocation useLoc);

    // Shared with resolveType's direct-syntax `[N][M]T` check (§15.1,
    // issue #953) — factored so the alias-substitution re-validation below
    // reports the identical diagnostic text rather than a drifting second
    // copy (LANE_RULES §6).
    void reportNestedInlineArrayError(SourceLocation loc);

    void checkOverrideSignatureMatch(MemberSymbol* derivedSym,
                                     MemberSymbol* baseSym);

    // #1614 (§12.1): a property/indexer `override` must match the base
    // member's signature — the property (return) type exactly, the accessor
    // set/get presence, and (for indexers) the index-parameter signature
    // (count, modifiers, types with the §12.1 T→T? widening). Mirrors the
    // method-override check (checkOverrideSignatureMatch) for the
    // property/indexer member kinds, which previously had NO check at all.
    void checkPropertyOverrideSignatureMatch(PropertySymbol* derived,
                                             PropertySymbol* base);

    // §14.2 (v0.182, #1579): are two `where <T>: ...` clauses on a type
    // parameter the SAME constraint set — compared order-insensitively and
    // after type-alias resolution? A null pointer denotes the type parameter
    // carrying no `where` clause at all (the empty set). Shared by
    // checkOverrideSignatureMatch's override-constraint-inheritance check.
    //
    // fix #8684 (§14.2, v0.357): `substA` — when non-null, the `a` side's
    // TYPE items are put through it before the comparison. §14.2 reads the
    // inherited set "under the implemented interface's or overridden base's
    // substitution": `class D: IBox<Num>` inherits `IBox<T>`'s
    // `where S: IBox<T>` as `where S: IBox<Num>` (T := Num), so a
    // restatement in that form restates the SAME set and is legal. The
    // interface-implementation path passes the implemented interface's own
    // type-argument substitution; every other caller leaves it null, and the
    // comparison is then the raw one it has always been.
    bool constraintSetsEquivalent(
        const ast::GenericConstraint* a,
        const ast::GenericConstraint* b,
        const std::function<TypeRef*(TypeRef*)>* substA = nullptr,
        // fix #8737 (§14.2, v0.376): `substB` — the RESTATED side's
        // substitution. The `b` side is written in the scope of the class
        // that DECLARES the implementation, which is not the class the
        // conformance is checked at when the implementation is INHERITED;
        // putting it in the implementing class's terms is what makes the two
        // sides comparable as TYPES.
        const std::function<TypeRef*(TypeRef*)>* substB = nullptr);

    // fix #2391 (§14.2/§2.8.2, v0.236): the IMPORTED-base analog of
    // `constraintSetsEquivalent`. Compares an override's locally-declared
    // `where T: ...` clause (the `ast::GenericConstraint* d` form) against an
    // IMPORTED base method's reconstructed clause set (the
    // `ImportedGenericConstraint* b` side-table form, populated by
    // ModuleLoader from MetaMember::genericParams). `b == nullptr` denotes the
    // imported base had no `where` clause for this parameter at all (the empty
    // set). Used by checkOverrideSignatureMatch when the base method is an
    // IMPORTED generic declaration (no `ast::MethodDecl`).
    bool derivedConstraintMatchesImported(
        const ast::GenericConstraint* d,
        const ImportedGenericConstraint* b,
        const std::function<TypeRef*(TypeRef*)>* substA = nullptr,
        const std::function<TypeRef*(TypeRef*)>* substB = nullptr);

    // fix #8738 (§14.2, v0.376): the IMPORTED-vs-IMPORTED arm of the same
    // comparison — both sides are module side-table entries, so both are
    // name-only TypeRefs until the substitution puts them in the implementing
    // class's terms.
    bool importedConstraintSetsEquivalent(
        const ImportedGenericConstraint* a,
        const ImportedGenericConstraint* b,
        const std::function<TypeRef*(TypeRef*)>* substA = nullptr,
        const std::function<TypeRef*(TypeRef*)>* substB = nullptr);

    // fix #10495 (§14.2, v0.361): the constraint set an `override` INHERITS
    // for one of its own type parameters — read through the base chain and
    // re-expressed in the DERIVING class's scope.
    //
    // §14.2: "An `override` of a generic method ... inherits the overridden
    // ... declaration's constraints. Omitting the `where` clauses is the
    // recommended spelling and means exactly the inherited set; the clauses
    // may instead be restated in an equivalent form", and "the inherited set
    // is read under the implemented interface's or overridden base's
    // substitution, its method type parameters renamed positionally".
    struct InheritedConstraint {
        // Is the set KNOWN? The EMPTY set is known (the chain declares no
        // clause at any level — a written clause would then ADD one); an
        // UNKNOWN set (an imported base whose side table is absent — stale
        // metadata) leaves the check skipped, the safe direction
        // (CLAUDE.md rule 4).
        bool known = false;
        // The clause that WRITES the set: a same-module ancestor's own
        // `where` clause, or an imported ancestor's reconstructed set (the
        // module side table — the exporter already materialized that set up
        // the chain and re-expressed it in the owning class's scope,
        // #8678).
        const ast::GenericConstraint* clause = nullptr;
        const ImportedGenericConstraint* imported = nullptr;
        // The writing scope's names, re-expressed in the deriving class's
        // scope: the base chain's class arguments composed hop by hop.
        std::unordered_map<std::string_view, TypeRef*> subst;
        // The writing method's own type parameter at this position — the name
        // §14.2's positional rename rewrites.
        std::string_view paramName;
        // The writing method's OWN type parameters, BY POSITION — the whole
        // list §14.2's positional rename rewrites: "The two declarations'
        // method-level type parameters, equal in number, correspond by
        // position (§11.2's *Generic members*), and the inherited set is read
        // under the implemented interface's or overridden base's substitution,
        // its method type parameters renamed positionally".
        //
        // The rename is a SIMULTANEOUS substitution of the WHOLE list, not a
        // rewrite of the parameter that carries the clause alone: the
        // inherited set's bound may name ANY of the writing method's own type
        // parameters (`where S: IBox<R>` names the second one), and a legal
        // restatement may rename any of them.
        std::vector<std::string_view> methodParams;
    };

    // fix #10495: the inherited set for the type parameter at position `gi`
    // of the overridden member. Fills `out`; `out.known` says whether the
    // set is known at all.
    void inheritedConstraintForParam(MethodSymbol* derived, MethodSymbol* base,
                                     std::size_t gi, InheritedConstraint& out);

    // fix #10495: does the override's own `where` clause restate the
    // inherited set exactly (§14.2's "restated in an equivalent form")?
    // `derivedParams` is the override's own type parameters, BY POSITION —
    // §14.2's positional rename writes the writing method's parameter at
    // position `i` under the override's parameter at position `i`.
    bool restatedSetMatchesInherited(
        const ast::GenericConstraint* derivedClause,
        const InheritedConstraint& inherited,
        const std::vector<std::string_view>& derivedParams);

    // Build the base-class generic substitution map (base class T → the
    // concrete arg the derived class binds it to) for an override pair, e.g.
    // Container<T> base, IntBox : Container<int> → {T → int}. Shared by
    // checkOverrideSignatureMatch and overrideParamsMatch (#1090).
    void buildBaseGenericSubst(
        MethodSymbol* derived, MethodSymbol* base,
        std::unordered_map<std::string_view, TypeRef*>& out);

    // The class-level core of buildBaseGenericSubst: the substitution for
    // `baseClass`'s generic parameters as bound through the base-type chain
    // from `derivedClass` (#6303). Property/indexer overrides use it directly.
    void buildBaseClassGenericSubst(
        const TypeSymbol* derivedClass, const TypeSymbol* baseClass,
        std::unordered_map<std::string_view, TypeRef*>& out);

    // §12.1/§22.5 (#1090): does the derived method's parameter list match the
    // base method's (same arity, same parameter types after generic subst)?
    // Used to pick the correct overload among several same-name base members
    // before validating an override. Non-reporting.
    //
    // `viaWidening`, when given, answers whether the match needed §12.1's
    // `T` -> `T?` widening of some parameter.
    bool overrideParamsMatch(MethodSymbol* derived, MethodSymbol* base,
                             bool* viaWidening = nullptr);

    // §12.1 (v0.340): does `over` override the virtual member `slot`? "Where
    // the override's signature matches one such member exactly and others only
    // through the `T`-to-`T?` widening above, it overrides the exact one
    // alone", so a widened match counts only when no other visible virtual
    // member of `over`'s base classes matches exactly. Non-reporting.
    bool overrideFillsSlot(MethodSymbol* over, MethodSymbol* slot);

    // §12.1: the member of `bases` (same-name base members, most-derived
    // first) that `derived` is checked against: the nearest declaration its
    // signature matches. A declaration that a nearer `override` in `bases`
    // already overrides is no candidate ("an override matches against the
    // nearest overridden declaration"). With no match, the nearest member of
    // the same parameter count, for the diagnostic. Non-reporting.
    MemberSymbol* overriddenMemberFor(MethodSymbol* derived,
                                      const std::vector<MemberSymbol*>& bases);

    // Slice S15: §12.2 forbids a derived class from reusing a base
    // CLASS member's name except to override a virtual/abstract base
    // member (§12.1). Interface members are excluded — re-declaring an
    // interface member is implementation (matching), not hiding.
    void checkHidingAndOverride();
    void checkObjectSlotOverrideSignature(const MethodSymbol* ms);

    bool methodIsAbstract(MethodSymbol* ms);

    // Slice S13: walk a concrete class's inheritance chain; every
    // abstract method name must be matched by a concrete method
    // somewhere in the chain. Name-based (overload-aware matching is a
    // later slice).
    void checkAbstractImplementations();

    // fix #11330 (§11.2 / §12.5, v0.377): the `abstract` / `closed` class's
    // OWN §11.2 obligations — every member of the interfaces it lists, which
    // it must declare `public abstract` or inherit.
    void checkAbstractClassInterfaceMembers(TypeSymbol* t);

    // Per §12: inheritance must be well-founded (no cycles).  Diamond
    // inheritance (shared base through multiple paths) is legal for interfaces
    // — each base is visited once per DFS path, not globally, so a shared
    // ancestor is not a cycle.  `onStack` = nodes currently being explored
    // (detecting true back-edges); `done` = fully-explored nodes that need
    // not be re-entered.
    bool checkCycleFrom(
        TypeSymbol* t,
        std::unordered_set<TypeSymbol*>& onStack,
        std::unordered_set<TypeSymbol*>& done,
        std::vector<TypeSymbol*>& path,
        std::unordered_set<TypeSymbol*>& reported);

    void resolveTopDecl(const ast::TopDecl& decl, Scope* parent);

    // fix #4047 (§27.8, v0.294): a chained alias-of-alias where the OUTER
    // alias is declared TEXTUALLY BEFORE the (one or more) inner aliases it
    // names cannot resolve through to the underlying type at the outer-alias
    // point — the inner alias's own `aliasedType` has not been processed
    // yet, so the alias-transparency arm in resolveNamed sees a null
    // `ctx_.resolvedType(...)` and falls through to the "Named, no
    // declaration" silent-unresolved state. After the forward pass every
    // inner alias's `aliasedType` IS populated, so we re-resolve any outer
    // alias that came back with the unresolved state and is now reachable.
    // Iterates to a fixed point so chains of arbitrary depth resolve in one
    // follow-on sweep (length-2 chains resolve in one iteration, longer
    // chains in O(chainLength); the iteration cap makes a user-written
    // alias cycle deterministic rather than infinite-loop).
    void resolveAliasForwardReferences(const ast::SourceFile& src,
                                        Scope* parent);

    // §26.4/§26.5 (#1599): recursively walks an extension target type's
    // generic-argument tree, binding each bare single-segment non-nullable
    // identifier as a block-level type parameter — at ANY nesting depth
    // (v0.183: `extension IEnumerable<Array<T>>` binds `T`). A generic arg
    // that is itself a generic instantiation (carries its own non-empty
    // genericArgs, e.g. `Array<byte>` or `Array<T>`) is a CONCRETE
    // instantiation head per §26.4 — that head name (`Array`) must NOT be
    // bound as a free type parameter; instead we recurse into its own
    // generic args to find any nested bare identifiers.
    //
    // `functionSlotDiagReported` is threaded through the recursion
    // (#4448, v0.303) so the §26.4 function-slot diagnostic fires
    // EXACTLY ONCE per extension head, even when function-type slots
    // are nested under multiple generic-instantiation heads
    // (`extension IEnumerable<Array<(T) -> T>>`).
    void bindExtensionTargetTypeParams(const ast::Type& target,
                                        Scope& extScope, Scope* parent,
                                        bool& functionSlotDiagReported);

    // fix #4144 (§26.2, v0.295): reject an ExtensionDecl whose resolved
    // target kind is outside §26.2's closed extendable list (a nullable
    // type directly, a choice, a function type, or an inline-array type).
    // Must run after `ext.targetType` has been resolved (its resolved
    // TypeRef is read via `ctx_.resolvedType`).
    void rejectDisallowedExtensionTarget(const ast::ExtensionDecl& ext);

    void resolveTypeDecl(const ast::TypeDecl& td, Scope* parent);

    void resolveMember(const ast::Member& m, Scope* parent);

    Symbol* lookupName(std::string_view name, Scope* scope);

    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): `lookupName`, plus
    // §2.7's rule that a bare type name's search ENDS at the first enclosing
    // type that has the name. Returns exactly what `lookupName` returns, and
    // writes the enclosing type whose body DECLARES a member of that name (and
    // so ended the search without supplying one) to `*stoppedAt`, or null when
    // the search ran to completion. See the definition for why a body scope
    // alone cannot express this.
    //
    // fix #6410 (§2.7 "Through nesting", warning row, v0.338): `resolving` is
    // the `ast::Type` node the caller is resolving RIGHT NOW, or null. It is
    // threaded only so §2.7's `property Color: Color` carve-out can ask "is
    // this member's own declared type the type being resolved?" without waiting
    // for `setResolvedType`, which `resolveType` writes only AFTER
    // `resolveNamed` has returned — i.e. after this lookup. Without it the
    // carve-out is unanswerable for the one member it exists to admit.
    Symbol* lookupBareTypeName(std::string_view name, Scope* scope,
                               TypeSymbol** stoppedAt,
                               const ast::Type* resolving = nullptr);

    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): does `owning`
    // declare an ACCESSIBLE member called `name` that is not a nested type?
    // `resolving` is `lookupBareTypeName`'s, passed on unchanged; see there.
    bool enclosingTypeMemberBlocksBareName(const TypeSymbol* owning,
                                           std::string_view name,
                                           const ast::Type* resolving = nullptr);

    // Slice 3d: walk a method/ctor body and resolve every type
    // ascription on LocalDecl / catch arm. Recurses through control-
    // flow constructs. Locals themselves are not registered here (that
    // happens later in ExprTypecheck); we only need their `: Type`
    // ascriptions resolved so identifier-on-local typing works.
    //
    // Slice 3f: also resolves types embedded in expressions —
    // NewExpr::type, TypeTestExpr::testType, TypeOfExpr::queriedType,
    // DefaultExpr::type, lambda return/param types — so ExprTypecheck
    // can type those expressions.
    void resolveTypesInBody(
        const std::vector<std::unique_ptr<ast::Stmt>>& body, Scope* scope);
    // §21.10 (v0.334): resolveTypesInBody with the innermost-enclosing-block
    // scope extent set (see currentBlockEndOffset_). Used at each nested-body
    // recursion so a local type's recorded extent is its OWN block's.
    void resolveTypesInNestedBlock(
        const std::vector<std::unique_ptr<ast::Stmt>>& body, Scope* scope,
        std::uint32_t blockEndOffset);
    void resolveTypesInStmt(const ast::Stmt& s, Scope* scope);
    std::string localTypePlace(const TypeSymbol* owner,
                               std::string_view typeName) const;
    void resolveTypesInExpr(const ast::Expr& e, Scope* scope);

    // §19: resolve the Type nodes embedded in a case-arm pattern (a typed
    // `var x: T` binding, a primitive `T` type pattern, or any nested
    // sub-pattern of a destructuring). Without this, `bp->type` carries no
    // resolved TypeRef and ExprTypecheck cannot type the bound name (so a
    // member access on it in the guard/body fails to resolve — issue: a
    // member-access guard `var c: Circle when c.r > 5` crashed codegen).
    void resolveTypesInPattern(const ast::Pattern& p, Scope* scope);

    TypeRef* resolveType(const ast::Type& t, Scope* scope);

    // §28.14 / §22.3 (v0.175): `scoped` is valid only on a FUNCTION-typed
    // parameter / field. Checks the RESOLVED type (so a type alias to a
    // function type is admitted transparently) and reports otherwise.
    // `what` selects the diagnostic wording ("parameter" / "field").
    void checkScopedIsFunctionTyped(const ast::Type* declaredType,
                                    Scope* scope, std::string_view name,
                                    std::string_view what,
                                    SourceLocation loc);

    // §28.1 "Type requirement" (v0.193; bare-type-parameter arm v0.196): the
    // `owned` modifier, in an owned-admitting DECLARATION position — a method
    // parameter, a return type, an `out` parameter, a lambda parameter, or a
    // function-type parameter/return slot — requires the declared type
    // (nullability stripped) to be a class type, an interface type, or a bare
    // type parameter. A move-only value type (an owning inline array, §15.3)
    // admits the marker but redundantly (its own move semantics already
    // transfer the obligation), so it is accepted with NO diagnostic. Any
    // other type — a primitive, `string`, a function type, an ordinary record,
    // an enum, a non-owning inline array, or the unit type — carries no
    // disposal obligation to transfer (§28.9, the same reasoning as §28.5's
    // field restriction) and is a compile error at `loc`. `positionDesc` names
    // the position for the diagnostic ("parameter", "return type", …). A bare
    // type parameter is ADMITTED here UNLESS it is constrained `where T: value`
    // (§28.1 v0.196, #1817): such a parameter can never be a class or interface,
    // so the marker could never be more than redundant and is rejected at the
    // declaration — the one decidable point (the constraint set is read from
    // currentMethodConstraints_ and currentOuterType_). The per-instantiation
    // erasure of the marker at value/runtime-managed substitutions of an
    // OTHERWISE-unconstrained bare parameter (v0.196) is the rest of #1817 and
    // is NOT enforced by this declaration-site check.
    // A no-op for admissible / move-only / unresolved (Error) types.
    void checkOwnedDeclType(const TypeRef* t, SourceLocation loc,
                            std::string_view positionDesc);

    // §28.14 (v0.180): a `scoped` parameter on a STATIC method is admitted
    // only when the method's return is `owned` — otherwise no call site can
    // ever resolve a bounding object (form 2 "using var" or form 3 "owned
    // field of this") for the stored callback/borrow: there is no receiver,
    // no constructed object, and no instance to hold the stored value.
    // Applies uniformly to function-typed and class/interface-typed `scoped`
    // parameters — both share the same bounding-object mechanism.
    void checkScopedStaticNeedsOwnedReturn(const std::vector<ast::Param>& params,
                                           bool isStatic, bool returnOwned,
                                           std::string_view methodName,
                                           SourceLocation loc);

    // §22.4 (v0.183, #1585): a `when true`/`when false` out-nullability
    // postcondition is admitted ONLY on an `out`/`out owned` parameter of
    // nullable type in a bool-returning method. `returnType` is the enclosing
    // method's declared return type (null for a void method or a non-method
    // context such as a constructor/operator/indexer, in which the clause is
    // never admitted). Reports a compile error for every ill-placed clause.
    void checkOutNullPostcond(const std::vector<ast::Param>& params,
                              const ast::Type* returnType, Scope* scope,
                              SourceLocation loc);

    // §17.14 / #3230 (family M11 of umbrella #3152) / #3619: the ONE
    // Resolver-side "what is this identifier's compile-time integer constant
    // value" resolver — walks `currentOuterType_`'s own const members and its
    // class base chain, then falls back to the lexical `scope`. Before #3619
    // `foldIntConstExpr` and `findConstShiftDomainFaultInScope` each spelled
    // this identifier-resolution closure inline, verbatim identical to each
    // other (the latter's own comment already said so); both now build their
    // `foldIntConst`/`findConstShiftDomainFault` resolver from this one
    // function so the two walks are guaranteed to keep agreeing. This is a
    // DIFFERENT resolution shape from `ExprTC::foldConstIdentTC` (lexical
    // scope only, via `lookupName`, no `currentOuterType_`/base-chain walk —
    // locals are not yet registered at type-resolution time) and from
    // `checkTypeConsts`'s own closure in TypeResolution_Checks.cpp (siblings
    // of ONE type's `members` only, no base-chain, no lexical scope) — #3619
    // declined to force those into this one, since collapsing them would
    // either narrow this walk or widen the sibling-only one. `d` is the
    // fold-depth `foldIntConst` threads through for the cyclic-reference
    // guard.
    std::optional<long long> resolveConstIdentInScope(std::string_view name,
                                                       int d, Scope* scope);

    // fix #11497 (§15.1 / §17.14 / §22.12, v0.377): the ONE class-level const
    // READER — the value of the member const `name` of `ts` or of its class
    // base chain. It is the shared half of `resolveConstIdentInScope` (the
    // BARE spelling) and `resolveQualifiedConstMember` (the QUALIFIED
    // spelling, `K.N`), so the two spellings of a class-level const cannot
    // read it differently — and the AST-carrier read (the class-3 seam the
    // imported-symbol ratchet counts) stays at ONE site in this file.
    // `found` says whether the const was FOUND; its value may still be
    // unevaluable (an initializer that does not fold). The walk stops at a
    // FOUND const and CONTINUES past one that is found but has no value.
    std::optional<long long> resolveConstMemberInType(TypeSymbol* ts,
                                                      std::string_view name,
                                                      int d, Scope* scope,
                                                      bool* found = nullptr);

    // §15.1 (issue #734): fold an inline-array size `N` to a compile-time
    // integer. N must be a compile-time integer expression: integer literals,
    // `const` declarations whose value is itself an int-const expression, and
    // arithmetic on these are all admitted. Returns nullopt when `e` is not a
    // foldable int-const (e.g. references a not-yet-bound local const, an enum
    // constant, or a non-integer expression). `depth` guards against cyclic
    // const references.
    std::optional<long long> foldIntConstExpr(const ast::Expr& e, Scope* scope,
                                              int depth);

    // §6.5 / §17.14 (v0.242, #3045): the fault probe paired with
    // `foldIntConstExpr` — same identifier resolution (`resolveConstIdentInScope`),
    // so both walks see the same const values. Called when the fold returns
    // nullopt, to tell "a constant shift count outside the §6.5 domain" (an
    // evaluation fault, a compile error at the constant expression) apart
    // from "not a foldable constant expression".
    ConstShiftDomainFault findConstShiftDomainFaultInScope(const ast::Expr& e,
                                                           Scope* scope);

    // fix #11461 (§6.1 / §17.14, v0.377): the second fault probe paired with
    // `foldIntConstExpr` — for the ONE integer division whose quotient is not
    // representable (`long.MinValue / -1` is 2^63). The fold performs the
    // division in the host's widest signed integer, where that pair is
    // undefined behaviour and traps, so the fold declines it and this probe
    // finds the fault. Same identifier resolution
    // (`resolveConstIdentInScope`), so the walk sees the same const values
    // the fold sees.
    bool findConstDivOverflowInScope(const ast::Expr& e, Scope* scope);

    // fix #11499 (§6.1 / §6.2 / §17.14, v0.377): the third fault probe
    // paired with `foldIntConstExpr` — for an ARITHMETIC overflow, a `+`,
    // `-` or `*` whose exact mathematical result has no 64-bit
    // representation. The fold computes the result in `__int128` (the
    // host's signed arithmetic is undefined on an overflow) and declines the
    // faulting node, so this probe finds it. Same identifier resolution
    // (`resolveConstIdentInScope`), so the walk sees the same const values
    // the fold sees.
    bool findConstArithOverflowInScope(const ast::Expr& e, Scope* scope);

    // fix #11497 (§15.1 / §17.14, v0.377): the fourth fault probe paired
    // with `foldIntConstExpr` — for a DIVISION BY ZERO at an inline-array
    // size. The fold declines a division by zero (the divisor is zero), so
    // this probe finds the fault. The PROVEN reading: only a divisor that
    // FOLDS TO ZERO is reported — at the resolver's stage a size's operands
    // may name a local const, which is not bound yet (ExprTC folds those
    // sizes later), so the conservative reading would report a division by
    // zero for a well-formed size. Same identifier resolution
    // (`resolveConstIdentInScope`), so the walk sees the same const values
    // the fold sees.
    bool findConstDivByZeroInScope(const ast::Expr& e, Scope* scope);

    // fix #11497 (§15.1 / §17.14 / §22.12, v0.377): the value of a
    // QUALIFIED class-level const — `K.N` — for a constant expression that
    // needs it. §15.1's Size admits a `const` reference as the size, and a
    // qualified `const` reference is a `const` reference like any other
    // (§2.7 rule 1 / §22.12), so an inline-array size may name one. The
    // shared folder's member-access arm asks its caller to resolve it, and
    // this is the resolver's answer: the type is the current module's own
    // type of that name (§2.7 rule 1) or an imported module's exported one
    // (§2.7 rule 2); the member is that type's class-level const (§22.12).
    std::optional<long long> resolveQualifiedConstMember(
        const ast::Expr& base, std::string_view member, Scope* scope);

    void resolveNamed(const ast::Type& t, Scope* scope, TypeRef& ref);

    // fix #4764 (§27.8, v0.307): the alias-transparency arm of resolveNamed
    // resolves a type alias's body by recursively calling resolveType on
    // `aliasedType`. A self-referential alias (`type Loop<T> := Loop<T>;`)
    // or a mutual cycle (`type A := B; type B := A;`) has no base case, so
    // that recursion was unbounded — a stack overflow (SIGSEGV), not a
    // diagnostic (#4764). This set tracks the `ast::TypeAlias*` declarations
    // currently being expanded on THIS call stack (push on entry to the
    // alias-transparency arm, pop via RAII on every exit path, including the
    // early returns) — a true on-stack guard, not a permanent "visited"
    // set, so it correctly flags a cycle of any length (direct self-cycle or
    // an N-alias mutual cycle) while still permitting the same alias to be
    // expanded again from an unrelated, non-recursive call site.
    std::unordered_set<const ast::TypeAlias*> aliasResolutionStack_;

    // fix #4784 (§27.8, v0.307): #4764's on-stack guard reports "is
    // recursive" at EVERY re-entrant push, but a single self-referential
    // occurrence can be re-entered more than once for reasons that have
    // nothing to do with there being more than one cycle: (a) a built-in
    // generic head (`Array<T>`, no user TypeSymbol) resolves its Named
    // TypeRef with `declaration == nullptr` by design (the "always-
    // available built-in type names" arm), which is the exact shape
    // `resolveAliasForwardReferences` (fix #4047) uses to detect an
    // UNRESOLVED forward alias reference — so it re-resolves an already-
    // correctly-rejected alias body a second time, re-walking the same
    // cyclic reference and reporting the same diagnostic at the same
    // location again (`Loop2 := Array<Loop2>`); (b) a compound alias body
    // (a function type's parameter AND return slot, e.g. `Fn3 := (Fn3) ->
    // Fn3`) has more than one top-level occurrence of the alias name, and
    // resolving occurrence A's "underlying type" re-walks the WHOLE body —
    // including occurrence B — while A is on-stack, then resolving
    // occurrence B independently re-walks the whole body again — including
    // A — while B is on-stack: each of the two occurrences gets reported
    // once from the other's expansion AND once from its own, four reports
    // for two real sites. Track which (alias, exact source location) pairs
    // have already been reported and skip a repeat at the SAME site — this
    // collapses (a) to one report and (b) to exactly one report per
    // DISTINCT occurrence (param and return still each get their own,
    // since they carry different locations — a genuinely distinct
    // reference is never suppressed, only a re-visit of one already
    // reported).
    std::set<std::pair<const ast::TypeAlias*, std::pair<std::uint32_t, std::uint32_t>>>
        reportedRecursiveAliasSites_;

    // §14.2 / Appendix C.4: at a generic instantiation site
    // (`Named<...>` type, including `new C<...>()`), verify every supplied
    // type argument satisfies the constraints its corresponding type
    // parameter declares in the type's `where` clause. `t` carries the
    // instantiation AST node (its span is the diagnostic location; its
    // `genericArgs` are the argument AST nodes — used to skip arguments
    // that are themselves generic params, those can't be classified
    // statically); `argRefs` are the resolved argument TypeRefs
    // (positionally aligned with `tsym->genericParams`); `scope` is used to
    // detect whether an argument name is an in-scope generic parameter.
    void checkGenericConstraints(const ast::Type& t, TypeSymbol* tsym,
                                 const std::vector<TypeRef*>& argRefs,
                                 Scope* scope);

    // §14.2 / fix #3160: the same check, but for an instantiation site
    // that does NOT have an `ast::Type` node — the receiver of a
    // `Type<...>.staticMember` access, where the IdentifierExpr carries
    // its `typeArgs` as `ast::Type*` children but no wrapping `ast::Type`
    // is constructed. Pre-#3160 this path built the instantiated TypeRef
    // inline in ExprTC and never called checkGenericConstraints, so a
    // `where T: sendable` (or any §14.2 constraint) was silently skipped.
    // The full rationale and the deferred-nested edge case the use-site
    // path cannot reach (the Resolver's `deferredNested_` /
    // `deferredTypeBoundFailures_` lists are local to the resolveTypes-
    // time instance) live on the public declaration above.

    // §14.2: check a single constraint `item` (one of class / value /
    // notnull / new() / a type-bound) against type argument `arg` (resolved)
    // for the type parameter named `paramName`. `useSite` supplies the
    // diagnostic span (the wrapping-form caller passes the instantiation
    // `ast::Type`'s `span.begin`; the use-site overload from fix #3160
    // passes the IdentifierExpr's span). `argAst` is the argument's AST
    // node (for its spelling); `boundScope` resolves a LOCAL type-bound
    // constraint's bound on demand (an imported bound arrives already
    // resolved — see `sema::GenericParamConstraint`, fix #3146).
    //
    // fix #9052 (§14.1 *Instantiation and its site* / §14.2 *Interface
    // conformance*, v0.359): `ownerArgs` carries the DECLARING generic's own
    // type arguments at this instantiation site — the map from each of its
    // type-parameter names to the argument supplied for it — EXCLUDING the
    // parameter `paramName` this constraint is checked against (that one
    // substitutes to the candidate, which the conformance walk already
    // applies). A bound that names one of the DECLARING generic's OTHER
    // parameters (`where T: IEntity<K>` on `class Repo<K, T>`) is read at the
    // instantiation site under those arguments (§14.1), so the map is
    // substituted into the bound before the conformance walk compares it
    // against the candidate's implemented interfaces. `nullptr` means "no
    // owner arguments" (the bound names no parameter of a generic owner).
    void checkOneConstraint(SourceLocation useSite, std::string_view paramName,
                            const GenericParamConstraint& item,
                            const ast::Type* argAst, TypeRef* arg,
                            Scope* boundScope,
                            const std::unordered_map<std::string_view,
                                                    TypeRef*>* ownerArgs);

    // §14.2: is the AST type node `t` a reference to a generic parameter
    // currently in scope (rather than a concrete type)? Used to skip
    // constraint checks on arguments whose classification is only known at
    // the outer instantiation.
    bool isGenericParamRef(const ast::Type& t, Scope* scope);

    // fix #5998 item 4 (§14.2 "A type parameter as the type argument", case
    // 1, v0.355): does the type parameter `name` in the current declaration
    // context CARRY the constraint `kind`?
    //
    // §14.2 case 1: "The argument is a type parameter `P` ... the constraint
    // is decided at that site, by `P`'s own constraints. ... A derived-property
    // constraint is guaranteed only by `P`'s carrying the same constraint,
    // since nothing is inferred." The parameter's own constraints are its
    // declaration's `where` clause — the extension block's for a block
    // parameter (§26.4: the block's parameters are constrained by its `where`
    // clause and nothing else), the enclosing type's for a type parameter,
    // the method's for a method parameter.
    //
    // The three clause sets are consulted in UNION — the same shape
    // `checkOwnedDeclType`'s `hasValueConstraint` uses: a name is bound by
    // whichever declaration declares it, and a shadowing name is a separate
    // binding the union cannot tell apart (the NARROW, under-rejecting
    // direction this codebase prefers for such a consultation).
    bool paramCarriesConstraint(std::string_view name,
                                std::string_view kind) const;

    // fix #5549 (§26.4, §14.2 v0.338): check a generic extension head's bare
    // block-parameter arguments against the extended type's declared
    // constraints, under the block's own `where` clause alone.
    void checkExtensionHeadConstraints(const ast::ExtensionDecl& ext,
                                       Scope* scope);

    // §14.2 / Appendix C.4 reference-vs-value classification of a resolved
    // argument TypeRef. Unknown means "can't classify here" (built-in named
    // type with no user declaration, generic param, Error) — the caller
    // defers rather than risk a false positive.
    enum class TypeCategory { Reference, Value, Unknown };
    TypeCategory categorize(const TypeRef* a);

    // §14.2 interface/base conformance: does `arg` (a Named TypeRef with a
    // resolved declaration) conform to `bound`'s instantiation (not just
    // its declaration — fix #4863, v0.307)? BFS over baseTypes and
    // baseTypeRefs in parallel; structural equality on TypeRef (incl. the
    // bound's generic args) decides the candidate's instantiation match.
    // Thin wrapper over the free function in TypeResolution.hpp so the
    // existing `this->argSatisfiesTypeBound(...)` call sites in this class
    // (the deferred-recheck / use-site / wrapping-form paths) stay
    // unchanged. The free function is callable directly from
    // ExprTypecheck_Calls.cpp's call-site constraint check, which the
    // Resolver's class method can't reach.
    bool argSatisfiesTypeBound(const TypeRef* arg, const TypeRef* bound,
                              SemaContext* ctx = nullptr) {
        return ::bezel::sema::argSatisfiesTypeBound(
            arg, bound, ctx ? ctx : &ctx_);
    }

    // §11.8 / §14.2 (v0.176, #807): a type-bound constraint failure recorded
    // DURING base-list resolution, re-checked after every type's baseTypes are
    // populated. The recurrence form `class Meters: INumber<Meters>` checks the
    // `where T: INumber<T>` bound on the INumber<Meters> instantiation while
    // Meters' own base list is still being resolved — Meters.baseTypes does not
    // yet contain INumber, so an eager check false-rejects the self-referential
    // conformance. Deferring the *report* (not the check) closes the ordering
    // hole for every mutually/self-referential conformance without weakening
    // the constraint: the re-check runs with complete base sets and reports
    // any persistent violation.
    struct DeferredTypeBoundFailure {
        SourceLocation loc;
        std::string param;      // constraint's type-parameter name
        std::string boundName;  // bound's declaration name (diagnostic)
        std::string argName;    // argument spelling (diagnostic)
        TypeRef* arg = nullptr;
        TypeRef* bound = nullptr;
        // fix-forward #10112 (§14.2 *Type-parameter bounds*, v0.361): was the
        // DECLARED bound OPEN — its type arguments still naming an enclosing
        // type parameter? The stored `bound` is the SUBSTITUTED one, so the
        // fact would otherwise be lost; the re-check needs it (see
        // `sema/OpenTypeBound.hpp`).
        bool boundIsOpen = false;
    };
    std::vector<DeferredTypeBoundFailure> deferredTypeBoundFailures_;
    // Flush deferredTypeBoundFailures_: re-run argSatisfiesTypeBound with all
    // base sets populated; report the entries that still fail. per §14.2.
    void recheckDeferredTypeBounds();

    // §11.8 (v0.176, #807): a class/record declaring conformance to an
    // interface with STATIC members (static methods / static operators) must
    // supply matching statics with exact signatures (the §11.2 rule applied
    // to statics: same name/arity/param types/param modifiers/return type
    // including `owned`; operators match by token + signature). Runs after
    // base types resolve. Covers both user static interfaces and the
    // stdlib §2.19 builtins (INumber/ISteppable/IParsable).
    void checkStaticInterfaceConformance();

    // §14.2 `where T: new()`: does the resolved argument type admit a
    // parameterless construction? The question itself is the SHARED free
    // function `sema::typeSatisfiesNewConstraint` (TypeResolution.hpp) —
    // every reader of the constraint asks it there, so the type-naming
    // site, the method-call site and the type-alias site cannot drift.

    // fix #4166 review follow-up (§14.2/§17.11, v0.298): a storage member's
    // own defaultability (used by `argSatisfiesNew`'s Record arm) is now
    // answered by the SHARED free function `sema::typeHasNoDefault`
    // (TypeResolution.hpp / .cpp — also called by `ExprTC::defaultIllFormed`,
    // ExprTypecheck_Exprs.cpp), not a Resolver-local method. The first
    // version of this fix (71dc4ce) added
    // `recordFieldTypeHasNoDefault`/`recordFieldTypeHasNoDefaultWalk` here;
    // both were removed once their logic was hoisted to the shared
    // function, per review's "strongly recommended" direction — see
    // TypeResolution.hpp's `typeHasNoDefault` declaration for the full
    // rationale.

    // §12.9 / issue #431: for each interface with variant generic parameters
    // (`out T` or `in T`), verify that every direct occurrence of those
    // parameters in the interface's member signatures (method return types,
    // method parameter types, property types) is in the correct position.
    // `out T` (covariant) must appear only in output positions; `in T`
    // (contravariant) must appear only in input positions. Nested positions
    // (T inside a function-type parameter or inside another generic's args)
    // are deferred — the composition rules are sound but handled separately.
    void checkVariancePositions();

    // §12.9 / §11.8 (v0.181, issue #1559): variance markers (`in`/`out`) are
    // interface-only syntax — the shared `GenericParam` grammar (Appendix
    // A.4) admits the marker on every generic-parameter list (classes,
    // records, enums, methods, type aliases, extension methods), but only an
    // interface's OWN type parameters may carry one; everywhere else it is a
    // compile error. A method's type parameters are never variant, even
    // inside an interface. Additionally, an interface that declares a static
    // member (a `static` method, or an operator — implicitly static, §25)
    // may not mark its own parameters variant either (§11.8). Driving loop
    // over top-level declarations; recurses into nested types.
    void checkVarianceMarkerScope();
    void checkVarianceMarkerScopeForType(TypeSymbol& t);
    void checkMethodGenericParamsNoVariance(Symbol* member);
    static bool declaresStaticMember(TypeSymbol& t);

    // §32.5: validate that the AST type `t`, appearing in an `extern` method
    // signature, is an FFI-compatible type. `returnPosition` permits the unit
    // type `()` (valid as a return type only). `declSpelling` names the
    // offending site for the diagnostic message ("parameter `x`" or "return
    // type"). Reports a §32.5 error when `t` is not FFI-compatible and returns
    // false; returns true when compatible. The check is shape-driven on the
    // AST so it recognizes the FFI-boundary named types
    // (CString/WString/RawBytes/IntPtr/UIntPtr), which have no user TypeSymbol.
    // `paramModifier` is the extern parameter's `ref`/`out` marker (empty for a
    // plain parameter and for the return slot). §32.13 clause 3 admits a
    // C-compatible record "by address only: as `ref`/`out` extern parameters",
    // so the modifier is part of the admissibility question, not decoration.
    bool checkExternType(const ast::Type& t, bool returnPosition,
                         const std::string& declSpelling, Scope* scope,
                         std::string_view paramModifier = {});

    // §32.5: the FFI-compatibility predicate without diagnostics. Used by
    // checkExternType and, recursively, for inline-array element types and
    // function-type parameter/return types. `returnPosition` permits unit.
    //
    // No longer `static` (v0.306): §32.5 admits `Ptr<T>` and §32.13's
    // single-field handle records, and neither can be decided from the AST
    // shape alone — the pointee gate and the C-compatible property both need
    // the record's declaration, which is reached through `scope`.
    bool isFfiCompatibleType(const ast::Type& t, bool returnPosition,
                             Scope* scope);

    // §32.13 clause 1 (v0.306), the derived property: "a record is
    // C-compatible iff every field's type is an FFI-compatible scalar (integer
    // types, `float`, `double`, `bool`, `IntPtr`, `UIntPtr`, `Ptr<T>`), an
    // inline array `[N]T` of such a scalar …, or another C-compatible record
    // (nesting; recursion is impossible — records are value types)". A per-path
    // cycle guard replaces the old depth cap: it fires only on a malformed
    // cyclic graph, never on a well-formed program.
    bool isCCompatibleRecord(const ast::Type& t, Scope* scope);

    // §32.13 clause 4 (v0.306), the typed-handle form: "A C-compatible record
    // with exactly one field, of *integer or pointer* scalar type (integer
    // types, `IntPtr`, `UIntPtr`, `Ptr<T>` — not `float`/`double`, not `bool`),
    // is FFI-compatible **directly** — parameter, return, `ref`/`out`, and
    // callback positions — marshalling exactly as its field."
    bool isSingleFieldHandleRecord(const ast::Type& t, Scope* scope);

    // §32.12 clause 1 (v0.306), the pointee gate: "`T` is drawn from the
    // **FFI-pointee set** — integer types, `float`, `double`, `bool`,
    // `IntPtr`, `UIntPtr`, and C-compatible records". Deliberately NOT §32.5's
    // scalar set: `Ptr<U>` is an FFI-compatible scalar but is not a member
    // here, "which is exactly what makes `Ptr<Ptr<U>>` inadmissible".
    bool isFfiPointeeType(const ast::Type& t, Scope* scope);

    // The `sema::TypeSymbol` a single-part named type resolves to through the
    // lexical scope chain, or null. A scope walk rather than
    // `ctx_.resolvedType` so the answer does not depend on whether the record
    // happens to be declared textually before the `extern` block that names
    // it — `run()` walks `topDecls` in declaration order. Deliberately the
    // SYMBOL, not its `ast::TypeDecl`: an imported record has no declaration
    // at all (the #3152 seam), and every fact these predicates need — the
    // declaration kind, the generic-parameter list, the field members and
    // their types — the symbol carries on both sides of a module boundary.
    const TypeSymbol* namedTypeSymbolInScope(const ast::Type& t,
                                             Scope* scope) const;

    // The symbol-side core of §32.13 clause 1, and the TypeRef predicates it
    // is built from. Split this way so there is ONE classification, reached
    // either from an `ast::Type` written in an extern signature or from a
    // field's resolved type — not two spellings that can drift.
    //
    // §32.13 clause 1 (v0.370): the property is "evaluated per-instantiation
    // for generic records", so the core takes the instantiation's type
    // arguments (`isCCompatibleRecordSymArgs`); a generic record with NO
    // arguments is not classified (the property is unevaluated, not false).
    bool isCCompatibleFieldTypeRef(
        const TypeRef* rt, std::unordered_set<const TypeSymbol*>& onChain);
    bool isFfiScalarTypeRef(const TypeRef* rt,
                            std::unordered_set<const TypeSymbol*>& onChain);
    bool isFfiPointeeTypeRef(const TypeRef* rt,
                             std::unordered_set<const TypeSymbol*>& onChain);

    // §32.13 clause 1 (v0.370) — the same property, read from a RESOLVED
    // type reference, so that a GENERIC record is evaluated PER
    // INSTANTIATION ("Per §3.6's common rules the property is computed never
    // declared, evaluated per-instantiation for generic records") and so that
    // the cycle rule is the coinductive one ("a type that is being decided
    // counts as compatible while its own members are looked at").
    //
    // `args` are the type arguments of the instantiation, or null when the
    // record is not instantiated (a non-generic record, or a generic one whose
    // arguments are not known — an uninstantiated generic record is NOT
    // classified, the conservative direction).
    bool isCCompatibleRecordSymArgs(
        const TypeSymbol* ts, const std::vector<TypeRef*>* args,
        std::unordered_set<const TypeSymbol*>& onChain);
    // The TypeRef-side entry: the record a resolved reference names, with that
    // reference's own type arguments.
    bool isCCompatibleRecordRef(const TypeRef* rt,
                                std::unordered_set<const TypeSymbol*>& onChain);
    // The type ARGUMENTS of the instantiation the AST node `t` names, when
    // the resolved reference carries them for the symbol `ts` (§32.13 clause
    // 1: "evaluated per-instantiation for generic records"). Null when there
    // is no instantiation to read.
    const std::vector<TypeRef*>* instantiationArgsOf(const ast::Type& t,
                                                      const TypeSymbol* ts) const;

    // ---- §32.12 clause 1: the `Ptr<T>` pointee gate at EVERY site -------
    //
    // §32.12 clause 1 (v0.370): "The pointee gate (per-instantiation,
    // §3.6-style diagnostics): `T` is drawn from the FFI-pointee set —
    // integer types, `float`, `double`, `bool`, `IntPtr`, `UIntPtr`, and
    // C-compatible records (§32.13). `Ptr<Ptr<U>>` is not admitted". stdlib
    // §10.5 spells the consequence: "any other instantiation is rejected at
    // the instantiation site with a diagnostic naming the set".
    //
    // The gate is the TYPE's rule, so it applies wherever a `Ptr<T>` is
    // WRITTEN — a parameter, a field, a local, a return type, a type
    // argument — not only inside an `extern` signature (where the FFI
    // boundary has its own refusal, `checkExternType`).
    //
    // ONE PLACE DECIDES. The sites are RECORDED while the type is resolved
    // (`recordPtrPointeeSite`, called from `resolveNamed`'s two `Ptr` arms)
    // and DECIDED in one deferred pass (`checkPtrPointeeSites`) that runs
    // after every member type is resolved — the order the rule needs, since
    // the pointee set is a DERIVED property of the pointee's own fields
    // (§32.13 clause 1). Deciding at the spelling instead would read a later
    // record's fields before they exist, and the answer would depend on the
    // order of the declarations.
    //
    // The SET is not written twice: `isFfiPointeeTypeRef` — the predicate the
    // FFI boundary reads — is the one that answers it.
    // One recorded `Ptr<T>` spelling.
    struct PtrPointeeSite {
        const ast::Type* spelling = nullptr;   // the `Ptr<T>` type node
        const TypeRef* pointee = nullptr;      // the resolved `T`
        TypeSymbol* enclosingType = nullptr;   // the generic body it sits in
        bool inExtern = false;                 // the FFI boundary owns it
        // The bare type parameter the pointee still names ("" when the
        // pointee is concrete). §3.6 rule 2: the property is "evaluated at
        // each instantiation, after substituting the type arguments", so a
        // pointee that still names a parameter is UNDECIDED here.
        std::string_view openParam;
        // TRUE when the enclosing METHOD binds that name — the binding is
        // the METHOD's, and a method's instantiations are not tracked, so
        // the site stays undecided (never a false refusal).
        bool boundByMethod = false;
    };
    std::vector<PtrPointeeSite> ptrPointeeSites_;

    void checkPtrPointeeSites();
    void checkPtrPointeeInstantiations();
    bool ptrPointeeAdmitted(const TypeRef* pointee);
    void reportPtrPointeeRefusal(const TypeRef* pointee, SourceLocation loc,
                                 const std::string& tail);
    // Record a `Ptr<T>` spelling. Called from `resolveNamed`'s two `Ptr`
    // arms — the no-shadowing path and the shadowing-redirect path, which
    // reach the same builtin identity and must therefore reach the same
    // verdict — and from the generic-alias arm, whose use site is an
    // instantiation of the aliased type (§27.8).
    void recordPtrPointeeSite(const ast::Type& spelling,
                              const TypeRef* pointee);
    // The name of the FIRST bare type parameter the reference still names —
// `T`, `Array<T>`, `Pair<T>` — or "" when it names none. §3.6 rule 2: such
    // a pointee is UNDECIDED at the declaration site ("the property is
    // evaluated at each instantiation, after substituting the type
    // arguments"), so the site is decided at the instantiation instead.
    std::string_view openTypeParamNameOf(const TypeRef* rt);

    // TRUE while an `extern` method signature is being resolved. The FFI
    // boundary has its OWN refusal for a `Ptr<T>` whose pointee is out of the
    // set (`checkExternType`, which reads the same predicate) and it names the
    // extern method and the offending parameter, so the general gate stands
    // down there and one site never carries two diagnostics.
    bool inExternSignature_ = false;

    // ---- §14.2: nested-generic constraint propagation -------------------
    //
    // When an outer generic's body instantiates an inner constrained generic
    // with one of the outer's own type parameters as the argument
    // (e.g. `class Box<W> ... C<W> ...` where `class C<T> where T: new()`),
    // the inner constraint cannot be checked while resolving the outer body —
    // W's classification is unknown there. The obligation is deferred to each
    // *concrete* instantiation of the outer generic (`Box<IFoo>` binds
    // W = IFoo, so `C<W=IFoo>` must satisfy `where T: new()`).
    //
    // Resolution is a single source-order pass, so the outer instantiation
    // site may be visited before *or* after the inner generic's body. To stay
    // order-independent we record both halves during the pass and join them in
    // a final step (checkDeferredNestedConstraints):
    //   - DeferredNestedObligation: one inner constraint that depends on an
    //     outer type parameter (recorded while resolving the outer body).
    //   - GenericInstantiation: one concrete instantiation of a user generic
    //     (recorded at every `Named<...>` site for a user TypeSymbol).

    // The TypeSymbol whose body is currently being resolved (set in
    // resolveTypeDecl). Null at module scope. Used to attribute a deferred
    // generic-param argument to the type parameter / owner it belongs to.
    TypeSymbol* currentOuterType_ = nullptr;

    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): the body scopes
    // of the enclosing types, innermost LAST, as (Scope*, owning TypeSymbol*)
    // pairs — pushed beside `currentOuterType_` in resolveTypeDecl and popped
    // with it. The type SCOPE CHAIN is already the §2.7 enclosing chain (a
    // nested type's body scope parents to the outer type's body scope), but a
    // body scope registers only the type's GENERIC PARAMETERS and NESTED TYPES
    // (§11.3/#482), never its fields, methods, properties or events — so the
    // chain silently SKIPS every enclosing member, which is the §2.7 defect
    // `lookupBareTypeName` exists to close. Pairing each body scope with its
    // owner is what lets that walk tell "this scope carried the name" from
    // "the type whose body this scope belongs to DECLARES a member of that
    // name" — a distinction the bare scope map cannot express.
    std::vector<std::pair<const Scope*, TypeSymbol*>> typeBodyScopes_;

    // §28.1 (v0.196, #1817): the generic constraints of the method/operator
    // whose signature is currently being resolved (set at the top of
    // resolveMember's MethodDecl/OperatorDecl branches, save/restored like
    // currentOuterType_). Consulted — in UNION with the enclosing type's
    // constraints (currentOuterType_->decl->genericConstraints) — by
    // checkOwnedDeclType so that an `owned` marker on a bare type parameter
    // constrained `where T: value` is rejected at the declaration (that
    // parameter can never be a class or interface, so the marker could never
    // be more than redundant). An operator carries no own constraints, so the
    // OperatorDecl branch sets this to null and the enclosing type supplies
    // the `where T: value` bound. Null outside a method/operator signature.
    const std::vector<ast::GenericConstraint>* currentMethodConstraints_ =
        nullptr;
    // #2713: the generic parameters the CURRENT method signature/body binds,
    // saved/restored exactly like currentMethodConstraints_ beside it.
    //
    // A method's type parameters and the enclosing type's are ONE name scope,
    // and the compiler already relies on that: the `where`-clause checker in
    // TypeResolution_Checks.cpp concatenates the two lists ("both are in
    // scope"). Nothing forbids a method parameter SHADOWING an enclosing one —
    // Appendix A.4's `GenericParam ::= Variance? Identifier` carries only the
    // variance restriction, no §13/§14/§28.1 rule imposes name uniqueness, and
    // sema/parser emit no shadowing diagnostic (not even for `M<T, T>`). So a
    // bare parameter NAME plus currentOuterType_ does not identify a binding.
    // The owning-element deferred obligation consults this to record only names
    // the enclosing TYPE binds; a name the method binds is a different
    // obligation whose bindings are not in instantiations_ at all (#2736(a)).
    // Null outside a method/operator signature; an operator declares no generic
    // parameters, so the OperatorDecl branch nulls it as well.
    const std::vector<ast::GenericParam>* currentMethodGenericParams_ = nullptr;

    // fix #10893 (§26.4 / §3.6 rule 2, v0.376): the EXTENSION DECLARATION
    // being resolved (null outside one). The §4.19 element chain reads the
    // block's parameter names from it — §26.4: the block's parameters
    // "count, for this rule, as parameters of each of its members".
    const ast::ExtensionDecl* currentExtensionDecl_ = nullptr;
    // fix #6968 (§21.10, §11.6, v0.340): the generic parameters of the TYPE
    // declaration whose body resolveTypeDecl is walking (null in a local
    // type's own walk, which declares none).
    const std::vector<ast::GenericParam>* currentTypeDeclGenericParams_ = nullptr;
    // fix #5998 item 4 (§14.2 "A type parameter as the type argument", case
    // 1 / §26.4, v0.355): the `where` clause of the EXTENSION BLOCK whose
    // head or members are currently being resolved (set in resolveTopDecl's
    // extension branch, saved/restored exactly like currentMethodConstraints_
    // beside it). It is the block's OWN parameters' constraint set — §26.4:
    // "the block-level type parameter ... the block's `where` clause and
    // nothing else" — and `paramCarriesConstraint` reads it wherever a
    // block parameter is the type argument of a constrained type (the
    // §14.2 case-1 decision AT THAT SITE: `extension Channel<T> where T:
    // sendable` names `Channel<T>`, whose §30.15 element requirement the
    // block's clause states). Null outside an extension block.
    const std::vector<ast::GenericConstraint>* currentExtensionConstraints_ =
        nullptr;

    // §21.10 (v0.334): true while resolving the members of a LOCAL type
    // declaration (`record`/`enum` in statement position). §21.10 forbids such
    // a type from referencing an enclosing generic parameter, and the only
    // place that fact is knowable is while walking that type's own field and
    // signature types — resolveNamed's "name is in scope only as a
    // generic-param marker" branch (the same branch §11.6/#3584's nested-type
    // rule fires in) is the single point every such reference passes through,
    // so the flag is what tells it to diagnose instead of recording a
    // declaration-less Named TypeRef.
    //
    // Set/restored around the member walk in resolveTypesInStmt's LocalTypeDecl
    // arm, on exactly the lifetime of the walk. A local type declares no type
    // parameters of its own (§21.10: the GenericParams? slot must be empty, and
    // Parser_Stmts.cpp rejects one), so EVERY generic-param marker reachable
    // from inside it belongs to an enclosing declaration — there is no own-param
    // carve-out to make, which is what distinguishes this from §11.6's nested
    // -type rule (whose `isOwnParam` loop admits the nested type's own).
    bool inLocalTypeMembers_ = false;

    // §21.10 "Scope and name discipline" (v0.334), the member-signature rule:
    // "The name may **not** appear in any **member signature of an enclosing
    // or sibling declaration** — parameter, return, field/property/indexer,
    // generic-constraint, or base/interface positions of the enclosing method
    // itself, or of any member of any type declared outside the local type."
    //
    // Set at the entry of resolveMember and of resolveTypeDecl's header
    // positions (base/interface list, generic constraints) — the declarations
    // whose types are a SIGNATURE — and cleared on entry to the two body
    // walkers, resolveTypesInBody and resolveTypesInExpr, which every member
    // body, contract clause, parameter default and initializer reaches.
    //
    // Clearing centrally in the two body walkers rather than at each of ~15
    // signature sites is what makes the flag exact: a member body is reached
    // only through those two, so "flag set" is precisely "this type reference
    // is being resolved in a member SIGNATURE", and a body position can never
    // be misread as one. resolveNamed consults it to pick the rule's own
    // diagnostic over the generic scope/unresolved ones.
    bool inMemberSignature_ = false;

    // §21.10 member-signature rule: the names of the local types declared in
    // the bodies of the type declaration whose members are about to be
    // resolved, collected BEFORE any member signature is walked.
    //
    // A local type reaches ctx_.module()->children only when its body is
    // walked, and a body is walked AFTER its own method's signature — so for
    // "the enclosing method itself" (its own return/parameter types) and for
    // any member declared BEFORE the method that declares the local type, the
    // symbol does not exist yet at signature-resolution time and the name
    // falls through to the generic "unresolved type name". Pre-collecting the
    // names is what lets the rule's diagnostic fire at those positions too.
    //
    // Names only: this set is consulted by the member-signature check alone
    // and never by ordinary name resolution, so it cannot widen what any other
    // lookup admits.
    std::vector<std::string> localTypeNamesInDecl_;

    // Record the local-type names declared directly in `body` (a member body's
    // top-level statement list — the position §21.10's own example uses).
    void collectLocalTypeNamesIn(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // §21.10 (v0.334): the source offset one past the end of the INNERMOST
    // enclosing statement block at the point currently being walked — the
    // "end of the enclosing block" a local type's name leaves scope at. Zero
    // means "not tracked here", which TypeSymbol::localScopeEndOffset reads as
    // "cannot prove the reference is out of scope", so an untracked region
    // admits rather than falsely rejecting.
    //
    // Set/restored around each nested-body recursion (do…end, if/elif/else
    // branches, loop bodies, try/catch/finally, and each callable's own body),
    // so the value at a LocalTypeDecl is exactly its innermost enclosing block
    // and not an outer one. Recorded onto the created TypeSymbol as
    // localScopeEndOffset, where resolveNamed's module-children fallback
    // consults it before admitting a reference.
    std::uint32_t currentBlockEndOffset_ = 0;

    // The member being resolved, for `localTypePlace`.
    const ast::Member* currentMember_ = nullptr;

    // §14.6 (v0.262, #3271): the METHOD declaration whose signature and body
    // are being resolved, so a self-naming generic call inside that body can be
    // attributed to the generic MEMBER's own node (§14.6: "each generic type is
    // a node, and each generic member is its own node"). Saved/restored on
    // exactly the lifetime of currentMethodGenericParams_ beside it, and nulled
    // by the operator and constructor branches for the same reason those null
    // the parameter list — a leaked pointer would attribute a later member's
    // call to the wrong node.
    const ast::MethodDecl* currentMethodDecl_ = nullptr;

    // fix #5111 (§14.6, v0.307): a Resolver-PRIVATE side table of the
    // annotated locals declared so far (in statement order) in the method
    // body currently being walked, consulted ONLY by
    // resolveGenericSelfEdgeReceiverType's variable-receiver lookup. This is
    // NOT a real symbol table — Resolver runs before ExprTypecheck, which is
    // the ONE place that constructs the real LocalSymbol for each local
    // (Symbol.hpp's own comment: "Slice 1 doesn't collect locals ... those
    // live inside method bodies which sema visits in typecheck slice 3+").
    // A first attempt at this fix called `ctx_.makeSymbol<LocalSymbol>()`
    // here directly and inserted it into the Resolver's Scope so the
    // existing `lookupName` path would find it — non-author review (R23)
    // MEASURED that this left TWO LocalSymbols per local in `ctx_.symbols()`
    // (Resolver's placeholder, with a null declType, plus ExprTypecheck's
    // real one), and any later lookup-by-name that assumed at most one
    // (`findLocal` in ExprTypecheck) could pick up the placeholder instead —
    // `sema_local_infer.explicit_ascription_wins` and
    // `sema_local_infer.no_initializer_no_ascription_no_type` both failed on
    // exactly that: a null `declType` from the wrong symbol. This map avoids
    // creating any Symbol at all: resolveTypesInStmt fills it as it walks
    // each LocalDecl/LocalConstDecl, and resolveGenericSelfEdgeReceiverType
    // reads the AST node straight out of it instead of going through
    // `lookupName`.
    //
    // Resolver's blocks share ONE flat Scope with no push/pop (unlike
    // ExprTypecheck's nested per-block scopes) — reviewer-measured — and
    // Bezel locals are function-scoped, so registering only locals already
    // declared earlier in statement order is the correct, sufficient
    // approximation: it does not need to (and does not attempt to) model
    // definite assignment or block-exit shadowing. Cleared at the start of
    // each method/operator/constructor body walk (mirrors currentMethodDecl_
    // being saved/restored around the same bodies) so no local from a
    // PRIOR member leaks into this one.
    std::unordered_map<std::string_view, const ast::Node*>
        currentAnnotatedLocals_;

    struct DeferredNestedObligation {
        TypeSymbol* outerType = nullptr;        // e.g. Box (owns outerParam)
        std::string_view outerParamName;        // e.g. "W"
        std::string_view innerParamName;        // e.g. "T" (on innerType)
        const ast::ConstraintItem* item = nullptr;  // the inner constraint
        const ast::Type* innerSite = nullptr;   // the `C<W>` AST node (span)
        // fix #10937 (§14.2 *Type-parameter bounds*, v0.376): the INNER type
        // the constraint belongs to (`C` above, `Node` in the self-referential
        // shape). The deferred discharge reads the bound under the INNER
        // type's own type arguments (§14.1), and the inner type's arguments
        // at the site are the ENCLOSING type's instantiation arguments when
        // the two are the SAME declaration (`class Node<T, S> where S:
        // Node<T, S>` — the constraint is Node's own, checked at each
        // instantiation of Node).
        TypeSymbol* innerType = nullptr;
    };
    std::vector<DeferredNestedObligation> deferredNested_;

    struct GenericInstantiation {
        TypeSymbol* type = nullptr;                  // e.g. Box
        TypeSymbol* enclosingType = nullptr;         // body this site sits in
        std::vector<TypeRef*> argRefs;               // concrete arg TypeRefs
        std::vector<const ast::Type*> argAsts;       // arg AST nodes (spelling)
        // The instantiation SITE's identity, used only as a per-site key for
        // "one diagnostic per site" dedup in the Pass-2 walks. For a
        // type-position spelling this is the `Box<IFoo>` ast::Type node; for a
        // static-member-access receiver (`Fac<string>.Make(…)`, fix #4582)
        // there IS no ast::Type node in the AST at all — the receiver is an
        // `ast::IdentifierExpr` carrying `typeArgs` — and that node stands in.
        // Only ever compared, never dereferenced, hence `const void*`.
        const void* siteKey = nullptr;
        // The site's source location. §3.6 rule 2 puts the per-instantiation
        // diagnostic AT the instantiation site, so every Pass-2 walk reports
        // here. Carried explicitly rather than derived from an ast::Type span
        // for the same reason as `siteKey` — the static-receiver spelling has
        // no ast::Type node to take a span from.
        SourceLocation loc;
        // #2713: the generic parameters the METHOD enclosing this site binds
        // (null outside a method signature/body). A chained obligation that
        // re-keys through this site must not attribute an argument name to
        // `enclosingType` when the METHOD binds that name — `class Outer<U>`
        // with `method M<U>()` containing `Inner<U>` would otherwise validate
        // the method's `U` against Outer's, the same misattribution the
        // recorder guards against at TypeResolution_Names.cpp.
        const std::vector<ast::GenericParam>* methodGenericParams = nullptr;
        // fix #10892 (stdlib §4.19 / spec §3.6 rule 2, v0.376): the METHOD
        // the site sits in. The §4.19 element chain re-keys an obligation to
        // the method that binds the parameter the substituted element still
        // names.
        const ast::MethodDecl* enclosingMethod = nullptr;
        // fix #10893 (stdlib §4.19 / spec §3.6 rule 2 / §26.4, v0.376): the
        // GENERIC EXTENSION BLOCK the site sits in. §26.4: the block's
        // parameters "count, for this rule, as parameters of each of its
        // members", so a parameter the substituted element still names is
        // bound by the MEMBER.
        const ast::ExtensionDecl* extDecl = nullptr;
    };
    std::vector<GenericInstantiation> instantiations_;

    // §14.6 (v0.262, #3271): one SELF-NAMING generic-member instantiation
    // request — a call inside generic member `M`'s own body that spells `M`
    // again with explicit type arguments (`M<...>(…)`, `this.M<...>(…)`,
    // `C.M<...>(…)`). This is the generic-MEMBER half of the §14.6
    // instantiation-request graph, which `instantiations_` cannot carry:
    // that record's node is always a generic TYPE, so a member's self-edge
    // has no representation there at all.
    //
    // Only the DIRECT self-loop is recorded, and only when the enclosing type
    // declares exactly one member of that name (checked at verdict time). Both
    // restrictions exist to make target attribution exact without a resolved
    // call graph: a self-loop is unconditionally inside its own SCC, so no SCC
    // walk is needed, and a unique name means the spelled callee can only be
    // the enclosing member. Mutual generic-member cycles and inference-supplied
    // type arguments are the recorded residual (see checkExpandingGenericMemberEdges).
    struct GenericMemberEdge {
        TypeSymbol* enclosingType = nullptr;         // declaring type of source
        const ast::MethodDecl* source = nullptr;     // the generic member
        std::vector<TypeRef*> argRefs;               // spelled type arguments
        std::vector<const ast::Type*> argAsts;       // their AST nodes
        SourceLocation loc;                          // the call site
    };
    std::vector<GenericMemberEdge> genericMemberEdges_;

    // §3.6 / §8.3 (v0.158, #1338): one hash-container instantiation site whose
    // key/element must be hashable. Recorded while resolving a
    // `Dictionary`/`OwningDictionary`/`Set`/`OwningSet` `Named<...>` annotation;
    // validated by checkHashContainerKeys() after every member type is resolved
    // (a record key's auto-hashable property depends on the record's own
    // members being resolved, which may happen after this site is visited).
    struct HashContainerSite {
        std::string_view container;   // "Dictionary" / "Set" / …
        std::string_view property;    // "key" / "element" (for the diagnostic)
        TypeRef* keyRef = nullptr;    // the K / T type argument
        const ast::Type* site = nullptr;  // the annotation node (span)
        // #1384: when keyRef is a generic parameter (declaration == null), the
        // enclosing type is stored so checkHashContainerKeys can walk
        // instantiations of that type to find the concrete bound for the key.
        TypeSymbol* enclosingType = nullptr;
    };
    std::vector<HashContainerSite> hashContainerSites_;

    // §28.11 / §15.3 (#3775): one element-category-slot instantiation site
    // whose bound must not be a move-only value type (an owning inline array
    // or an owning-classified choice, §15.3). Recorded for every slot the
    // element-slot-policy table's move-only row covers and that no other
    // check already excludes: the sole slot of a borrowing collection
    // (Array/LinkedList/Set/Stack/Queue/SortedSet), both slots of
    // Dictionary<K,V>/SortedDictionary<K,V>, and OwningDictionary<K,V>'s KEY
    // slot only — its VALUE slot is the owned slot owningElementBadDesc
    // already rejects for every value type (move-only included), so
    // recording it again here would just duplicate that diagnostic.
    // Owning{Array,LinkedList,Set,Stack,Queue}'s sole slot is the owned slot
    // for the same reason and is likewise not recorded.
    //
    // A choice's classification is not decidable until its case payloads are
    // resolved (which may happen after this site is visited, exactly the
    // #1338 hashContainerSites_ rationale above), so the decision is deferred
    // to checkElementCategoryInstantiations() — modelled on
    // hashContainerSites_ / checkHashContainerKeys (concrete slots) and
    // owningElementSites_ / checkOwningElementInstantiations (the bare-
    // generic-parameter Pass 2 re-check against each instantiation of the
    // enclosing generic type).
    struct MoveOnlyElementSite {
        std::string_view container;   // "Dictionary" / "Array" / …
        std::string_view slotName;    // "K" / "V" / "T" (for the diagnostic)
        TypeRef* elRef = nullptr;     // the slot's type argument
        const ast::Type* site = nullptr;  // the annotation node (span)
        TypeSymbol* enclosingType = nullptr;  // for the bare-param Pass 2 recheck
    };
    std::vector<MoveOnlyElementSite> moveOnlyElementSites_;

    // §22.3 (v0.338, #5986): every function TypeRef written with a `ref` slot,
    // recorded at its resolution point (resolveType's Function case) and
    // checked once, after classification, by checkRefSlotFunctionTypes().
    // One recording site covers every position a function type is written:
    // parameter, local, field, property, method return, generic argument and
    // alias. The check cannot run at resolution time: a choice's classification
    // is not yet known there.
    struct RefSlotFunctionSite {
        const ast::Type* site = nullptr;  // the function-type annotation node
        TypeRef* fnRef = nullptr;         // its resolved Function TypeRef
    };
    std::vector<RefSlotFunctionSite> refSlotFunctionSites_;

    // stdlib §4.14 / spec §14.4 (#3794): one OwningBuffer<T>/Span<T>/
    // ReadOnlySpan<T> element slot whose T is a bare generic parameter of the
    // ENCLOSING type, e.g. `field: OwningBuffer<T>` inside `class H<T>`. The
    // declaration-site check cannot decide such a site (no concrete T is
    // known), so it is recorded here and re-checked per instantiation of the
    // enclosing type by checkOwningBufferSpanMoveOnlyInstantiations(). Modelled
    // on MoveOnlyElementSite above — same shape, separate collection because
    // the diagnostic cites §14.4 not §28.11 (different rule, different
    // message). A concrete move-only T is rejected INLINE at the annotation
    // site (TypeResolution_Names.cpp) and is NOT recorded here — the predicate
    // answers true for it immediately, with no second-pass deferral needed.
    struct OwningBufferSpanMoveOnlySite {
        std::string_view container;       // "OwningBuffer" / "Span" / "ReadOnlySpan"
        std::string paramName;            // bare generic parameter name (e.g. "T")
        const ast::Type* site = nullptr;  // the `OwningBuffer<T>` annotation node
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
    };
    std::vector<OwningBufferSpanMoveOnlySite> owningBufferSpanMoveOnlySites_;

    // stdlib §4.2 / spec §14.4 / §3.6 rule 2 (#2713): one owning-collection
    // instantiation whose owned element slot is a bare generic parameter of the
    // enclosing generic type, e.g. `OwningLinkedList<T>` inside `class H<T>`.
    // The declaration-site check cannot decide such a site (no concrete type is
    // known), so it is recorded here and re-checked per instantiation of the
    // enclosing type by checkOwningElementInstantiations().  Modelled on
    // hashContainerSites_ above — the existing precedent for this exact shape.
    struct OwningElementSite {
        std::string_view container;       // "OwningLinkedList" / "OwningArray" / …
        std::string_view paramName;       // the bare type parameter, e.g. "T"
        const ast::Type* site = nullptr;  // the `OwningLinkedList<T>` node
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
    };
    std::vector<OwningElementSite> owningElementSites_;

    // fix #10892 (stdlib §4.19 / spec §3.6 rule 2, v0.376): the §4.19
    // `FrozenArray<T>` element-type restriction's DEFERRED half now lives in
    // ONE place — the ExprTC pass that discharges it — so the Resolver keeps
    // no table of its own. The obligation is PUBLISHED on the SemaContext
    // (`noteFrozenArrayElement`), keyed on the declaring method or on the
    // declaring type, and the ExprTC pass reads it there.

    // stdlib §6.4 / spec §14.1 (#10986) — the `Atomic<T>` / `AtomicInteger<T>`
    // ELEMENT restriction's sites. §6.4 restricts the element type to the
    // cell-sized primitives and says "Instantiating `Atomic<T>` with any type
    // outside that list … is a compile error"; §14.1 makes a NAMED type an
    // instantiation — "a constructed type in a field, local, parameter, or
    // return type annotation, in a base clause or interface list, in a `where`
    // bound, in a choice payload or inline-array element type, in a type alias
    // (§27.8), or as a type argument of another constructed type is an
    // instantiation site, as are a `new` expression, …".
    //
    // The sites are RECORDED while the types are resolved and DECIDED in ONE
    // deferred pass (`checkAtomicElementSites`), after every member type is
    // resolved — the §32.12 `Ptr<T>` gate's shape (#11069): the rule is
    // asked in ONE place, and the open (generic-parameter) sites are decided
    // at each instantiation that makes the binding concrete (§3.6 rule 2).
    struct AtomicElementSite {
        const ast::Type* spelling = nullptr;  // the `Atomic<T>` type node
        const TypeRef* element = nullptr;     // the resolved `T`
        AtomicFamily family = AtomicFamily::Atomic;
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
    };
    std::vector<AtomicElementSite> atomicElementSites_;

    void recordAtomicElementSite(const ast::Type& spelling, const TypeRef* element,
                                 AtomicFamily family);
    void checkAtomicElementSites();

    // §15.1.1 / §3.6 rule 2 (fix #4678): one `[N owned]T` inline-array
    // annotation whose element T is a bare generic parameter of the ENCLOSING
    // type, e.g. `private _slots: [4 owned]T?;` inside `class Pool<T>`. The
    // declaration-site check (resolveType's InlineArray arm, TypeResolution_
    // Names.cpp) cannot decide such a site (no concrete T is known there), so
    // it is recorded here and re-checked per instantiation of the enclosing
    // type by checkOwningInlineArrayElementInstantiations() — mirrors
    // OwningElementSite/checkOwningElementInstantiations immediately above,
    // which covers the NAMED owning-collection family (OwningArray<T>, …).
    // `[N owned]T` cannot reuse that struct/pass directly: it is
    // TypeRef::Kind::InlineArray, not a Named type with a `headName()` to key
    // `container` by, and the shared Pass 2's diagnostic text is written
    // around a container name ("`Container<…>` requires …") that does not fit
    // an inline array's `[N owned]T` spelling — see #4678 for the fuller
    // rationale against generalizing the shared pass instead.
    struct OwningInlineArrayElementSite {
        std::string_view paramName;       // the bare type parameter, e.g. "T"
        const ast::Type* site = nullptr;  // the `[N owned]T` annotation node
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
    };
    std::vector<OwningInlineArrayElementSite> owningInlineArrayElementSites_;

    // fix #2735: imported generic TypeSymbols whose member surface has already
    // been swept by recordImportedOwningElementObligations(). The sweep is a
    // property of the TYPE, not of the instantiation site, so a dependency
    // instantiated at twenty sites must not push twenty identical obligations
    // (Pass 2 would collapse them via its `reported` key, but the quadratic
    // site x instantiation walk would not).
    std::set<TypeSymbol*> importedOwningElementScanned_;

    // fix #2911 + fix #2962 (§17.4 / §3.6 rule 2, v0.241): one `x as T` in a
    // generic body whose target is a bare type parameter OF THE ENCLOSING TYPE.
    // §17.4: "When the target is a generic type parameter, the check applies
    // per instantiation (§3.6 rule 2)". A METHOD's own parameter is excluded
    // here (its bindings are calls, which ExprTypecheck sees and this pass does
    // not) and is handled by ExprTC::checkDeferredAsTargetInstantiations —
    // the same split, and the same shadowing guard, as the #2713 owning-element
    // obligation beside it.
    struct AsTargetSite {
        std::string_view paramName;           // the bare parameter, e.g. "T"
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
        SourceLocation loc;                   // the `x as T` expression
    };
    std::vector<AsTargetSite> asTargetSites_;

    // Record an `x as T` site when `t` is a bare parameter of the enclosing
    // TYPE; a no-op otherwise. Called from resolveTypesInExpr's TypeTestExpr
    // arm, where `t` has just been resolved.
    void recordAsTargetSite(const ast::Type& t, SourceLocation loc);

    // §22.12 rule 3/4 (v0.262, #3272): a `static readonly` field or
    // auto-property declared at a bare generic parameter of the enclosing
    // type (`T`, `T?`) is admitted at the declaration (no classification is
    // decidable there) and classified per instantiation, after substitution.
    // Recorded during checkTypeStaticFieldDomains(), validated by
    // checkStaticReadonlyBareTInstantiations() at the end of `run()`, when
    // every instantiation has been recorded.
    //
    // Modelled on AsTargetSite (#2911) and OwningElementSite (#2713) — the
    // existing per-instantiation precedents beside it. `paramName` keys the
    // substitution the per-instantiation pass walks; `enclosingType` is the
    // body whose instantiations_ it walks; `memberKind` discriminates field
    // from auto-property only for the diagnostic message — the rule is the
    // same.
    struct StaticReadonlyBareTSite {
        std::string_view paramName;           // the bare parameter, e.g. "T"
        std::string_view memberName;          // the field/property name
        bool isField;                         // field vs auto-property
        SourceLocation declLoc;               // the field/property declaration
        TypeSymbol* enclosingType = nullptr;  // the generic body it sits in
    };
    std::vector<StaticReadonlyBareTSite> staticReadonlyBareTSites_;

    // Record a `static readonly` field/auto-property whose declared type is
    // a bare parameter of the enclosing TYPE. The per-instantiation pass
    // consumed this list at the end of `run()`.
    void recordStaticReadonlyBareTSite(std::string_view paramName,
                                       std::string_view memberName,
                                       bool isField,
                                       SourceLocation declLoc,
                                       TypeSymbol* enclosingType);

    // §14.2: record deferred obligations for an inner instantiation whose
    // argument `argAst` is a generic parameter of the type currently being
    // resolved. `innerParam` is the inner generic's parameter the argument
    // binds (its constraints, looked up in `innerDecl`'s `where` clauses, are
    // the obligations); `innerSite` is the inner `Named<...>` AST node.
    //
    // fix #9209 (§14.2 *A type parameter as the type argument* case 1, v0.361):
    // `skipTypeItems` is true when the TYPE bound of the inner parameter was
    // already DECIDED at this site (by the argument parameter's own declared
    // constraints — see `decideOpenParamTypeBound`), so the deferred
    // obligation would be redundant: the parameter's own constraints decide
    // the bound at EVERY substitution, which is strictly stronger than the
    // instantiation-site discharge this list performs.
    void recordDeferredNested(const ast::Type& argAst,
                              const GenericParamSymbol& innerParam,
                              const ast::TypeDecl& innerDecl,
                              const ast::Type& innerSite,
                              bool skipTypeItems = false,
                              TypeSymbol* innerType = nullptr);

    // fix #10105 (§14.2 "A type parameter as the type argument" case 1,
    // v0.363): the SAME guarantee question, asked for an IMPORTED inner type.
    //
    // `recordDeferredNested` reads the inner type's constraint items off the
    // DECLARING NODE's `where` clauses, so it cannot run for an imported type
    // (there is no `ast::TypeDecl` for one) — and with it the §14.2 case-1
    // guarantee question for the `notnull` / `class` / `value` / `new()` /
    // derived-property kinds was never asked at the importer. This asks it of
    // the SYMBOL's items (`GenericParamSymbol::constraints`, carried by the
    // metadata), by the same rule (`paramGuarantees`) and with the same
    // diagnostic.
    //
    // The TYPE bound is not asked here: `decideOpenParamTypeBound` decides it
    // at the naming site, for a local and an imported inner type alike.
    void checkImportedOpenParamGuarantee(const ast::Type& innerSite,
                                         TypeSymbol* innerType,
                                         const GenericParamSymbol& innerParam,
                                         const ast::Type& argAst);

    // fix #9209 (§14.2 *A type parameter as the type argument* case 1 and
    // *Interface conformance* rule 6, v0.361): the constraint a naming states
    // for an OPEN type parameter is decided AT THAT SITE, by the parameter's
    // OWN declared constraints — not by the enclosing type's instantiation
    // sites. §14.2 case 1: "The argument is a type parameter `P` ... the
    // constraint is decided at that site, by `P`'s own constraints. `P`
    // satisfies the constraint exactly when its constraints guarantee it at
    // every substitution they admit, as a matter of language rule".
    //
    // `decideOpenParamTypeBound` performs that decision for the TYPE bound of
    // the inner parameter and REPORTS the §14.2 refusal when the argument
    // parameter's declared bounds do not imply it. It answers false when the
    // question is not decidable here (a method-level parameter binds at the
    // call site; a bound that cannot be resolved at this site; the self-bound
    // `where T: IComparable<T>`, whose guarantee is a different question) —
    // the deferred path then decides, as before.
    //
    // fix #10081 (§14.2 *A type parameter as the type argument* case 2,
    // v0.361): a NULLABLE argument (`C<B?>`) is refused for a type bound here
    // whatever the argument parameter binds to, and that question IS decidable
    // at this site for a METHOD's own type parameter too (the `?` is on the
    // naming's argument) — so the refusal fires for the method-level spelling
    // as well, at the naming.
    bool decideOpenParamTypeBound(const ast::Type& t, TypeSymbol* tsym,
                                  std::size_t pi,
                                  const GenericParamSymbol& gp,
                                  const ast::Type& argAst,
                                  const std::vector<TypeRef*>& argRefs,
                                  Scope* scope);

    // fix #10081 (§14.2 *A type parameter as the type argument* case 1 and
    // case 2, v0.361): does the METHOD whose signature/body is being resolved
    // bind the named type parameter? A method's type parameters and the
    // enclosing type's are ONE name scope but TWO different bindings (#2713):
    // the enclosing type's list (`currentOuterType_->genericParams`) does not
    // carry the method's, so a naming whose argument is the METHOD's own
    // parameter (`method M<B>(c: C<B?>?) where B: IFoo`) is invisible to the
    // enclosing type's lookup.
    bool methodBindsTypeParam(std::string_view name) const {
        if (!currentMethodGenericParams_) return false;
        for (const ast::GenericParam& gp : *currentMethodGenericParams_)
            if (gp.name == name) return true;
        return false;
    }

    // fix #9209 (§14.2 *A type parameter as the type argument* case 1,
    // v0.361): the RE-ENTRANCY guard for `decideOpenParamTypeBound`.
    //
    // Resolving the bound AST re-enters the resolver: the bound may NAME a
    // generic whose own parameter is constrained by that same bound — the
    // stdlib's `where T: INumber<T>` recurrence, spelled by a user as
    // `interface IZ<T> where T: IZ<T>` — and resolving THAT naming runs this
    // check again. Without the guard the two calls recurse until the stack
    // overflows. The inner call decides nothing (the guard answers "not
    // decidable here"), and the outer one then reads the bound's own shape —
    // the self bound, which this check does not decide.
    bool inOpenParamTypeBound_ = false;

    // fix #11370 (§14.2, v0.376): the RE-ENTRANCY guard for resolving a
    // constraint's BOUND AST — the sibling of `inOpenParamTypeBound_` above,
    // on the OTHER reader of the same bound.
    //
    // THE CAUSE. §14.2 reads a type bound "at the instantiation, under the
    // arguments that instantiation supplies". A bound that NAMES the very
    // generic that declares it — `class A<T> where T: IA<A<A<T>>>` — makes
    // reading the bound expand the bound: resolving `IA<A<A<T>>>` resolves
    // its type argument `A<A<T>>`, and resolving THAT instantiation runs
    // the constraint check for A's own parameter again, which resolves the
    // bound again. The expansion is a FIXED POINT (the bound's shape does
    // not grow), so the recursion never ends: the compiler dies with a
    // SIGSEGV while resolving the DECLARATION — the bound is never even
    // read at an instantiation.
    //
    // THE GUARD. Resolving a bound is guarded PER BOUND (keyed by the
    // bound's own AST node): a re-entrant resolution of the SAME bound
    // answers "not decidable here" (no diagnostic), exactly as
    // `decideOpenParamTypeBound`'s own guard answers for the open-parameter
    // reader. Keying it per bound — not with one global flag — keeps a
    // DIFFERENT bound readable while this one is being read: the guard
    // answers "this bound is already being read", not "some bound is".
    //
    // This is a CYCLE guard, not a depth limit: it fires only when the SAME
    // bound is being resolved higher up the stack, so a program that nests a
    // bound DEEPLY but FINITELY (`A<A<A<int>>>`) is still resolved in full.
    std::unordered_set<const ast::Type*> resolvingConstraintBounds_;

    // fix #11370 (§14.2, v0.376): resolve a constraint's bound AST under the
    // re-entrancy guard above. Returns nullptr when the bound cannot be
    // resolved HERE — either because it is already being resolved higher up
    // the stack (the re-entrant case) or because the AST node names nothing.
    TypeRef* resolveConstraintBound(const ast::Type& ast, Scope* scope);

    // fix #9209 (§14.2 *Interface conformance* rule 6, v0.361): does the type
    // parameter `p`'s OWN declared constraint set GUARANTEE the type bound
    // `required`? Rule 6: "T is a type parameter whose constraints guarantee
    // conformance to I: a type-bound constraint naming I or an interface
    // extending I, or a class bound naming a class that conforms to I under
    // rule 1, directly or through a `where T: U` chain." `depth` bounds the
    // `where T: U` chain walk (a cyclic chain decides nothing).
    //
    // fix #10046 (§14.2 *A type parameter as the type argument* case 1,
    // v0.361): `indeterminate` is set when the answer is not "no" but
    // "cannot be told here" — the parameter's declared bound is the
    // ENCLOSING declaration itself, so the guarantee reads that
    // declaration's own base chain, which is still being built when the
    // naming being checked is one of its base clauses.
    //
    // fix #10126 (§14.2, v0.361): the same "cannot be told here" answer is
    // given for the INDIRECT route — the guarantee walk meets a bound
    // declaration whose own base list is NOT RESOLVED YET: the enclosing
    // declaration whose base clause is being resolved (§11.2 records each
    // base clause as it is resolved), or a declaration DECLARED LATER IN THE
    // MODULE, whose header this pass has not reached yet (module-level
    // forward references are legal). The walk cannot finish there, so it
    // does not answer "no".
    bool outerParamGuaranteesTypeBound(const GenericParamSymbol& p,
                                        const TypeRef* required, Scope* scope,
                                        int depth = 0,
                                        bool* indeterminate = nullptr);

    // §14.2: final join — for every deferred inner obligation, re-check it
    // against each concrete binding the outer type's instantiation sites
    // supply for the obligation's outer parameter.
    void checkDeferredNestedConstraints();
};

}  // namespace bezel::sema
