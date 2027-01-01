#pragma once

// Private implementation header for the expression-typecheck worker.
//
// Declares the `ExprTC` worker class (sema slice 3 — see ExprTypecheck.hpp for
// the milestone narrative) whose methods are defined across several translation
// units (ExprTypecheck.cpp and ExprTypecheck_*.cpp). This mirrors the codegen
// refactor (cf. LlvmBackend_impl.hpp): the public surface stays in
// ExprTypecheck.hpp (the `typecheckExpressions` free function), while the worker
// class — previously placed entirely inline in an anonymous namespace — is split
// so its definitions can live in separately-compiled units.
//
// `Scope` is declared as a PRIVATE nested type of `ExprTC`. A namespace-scope
// `bezel::sema::Scope` also exists in TypeResolution.cpp; nesting it here avoids
// a program-wide ODR violation. Member bodies refer to it unqualified, which
// resolves to the nested type, so the bodies need no change.

#include "common/BuiltinRegistry.hpp"  // common::BuiltinFormals (fix #3424 / #3425)

#include <cerrno>
#include <cmath>      // std::isfinite — fix #5194 (§4.3, v0.312)
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "sema/BuiltinPropertyRead.hpp"
#include "sema/ConstFold.hpp"  // ConstIfDecider (fix #11445)
#include "sema/ImportedConstant.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/Symbol.hpp"
#include "sema/GenericParams.hpp"  // TypeParamConstraintKinds — §14.2 case 1 (#9585)
#include "sema/TypeRef.hpp"

namespace bezel::sema {

enum class FrozenArrayElement;  // sema/FrozenArrayElement.hpp

// fix #8360 (§26.5 rule 2 / §27.6 *No unbound instance-method reference*,
// v0.361): is this method a STATIC member? §26.5 rule 2's own list is what a
// type name reaches — "the type's nested types, enum constants and static
// members" — so the static-ness of a member decides whether a type-name
// access can supply it. An OPERATOR is not a static member (§22.6), but it is
// not an instance member either: it is reached through a VALUE, so it reads
// as static here (a type name never supplies an operator, and the type-name
// check must not refuse one).
inline bool methodIsStatic(const MethodSymbol* ms) {
    if (!ms) return false;
    if (ms->isOperator) return true;
    for (std::string_view mod : ms->modifiers)
        if (mod == "static") return true;
    return false;
}

// Declared in WithFamily.hpp (fix-forward 2 #9481: the built-in-record `with`
// component table, read by `withBuiltinRecordComponentType`).
struct BuiltinRecordComponent;

// Declared in TypeResolution.hpp. Forward-declared rather than included to keep
// this header's include graph unchanged. #2787: the §14.2 rule-3 self-recurrence
// test now lives there as the single shared definition.
bool typeRefEqual(const TypeRef* a, const TypeRef* b);
// fix #8186 (spec §14.2 rule 3, v0.355): the shared predicate walks the
// interface's EXTENSION CHAIN, so it takes the SemaContext (the §14.1
// substitution allocates its result there).
bool selfComparableIface(SemaContext& ctx, const TypeRef* t,
                          const TypeSymbol* icomparable);

// fix #11467 (§2.3 / §2.7 rule 2 / §30.3, v0.377): the head name ("Task" or
// "OwningTask") of a receiver type that names the BUILT-IN `Task` / `Task<T>`
// / `OwningTask<T>`, empty for every other type.
//
// The predicate itself lives in `sema/BuiltinTaskFamily.hpp` — the ONE
// definition sema and codegen share, because §2.3's Task-family row is
// Shadowable=Yes: a USER class named `Task` (declared here or IMPORTED) is
// an ordinary type, and the two sides must agree on which is which.

// fix #5194 (§4.3/§5.2, v0.312): parse a `float` literal text to its correctly-
// rounded IEEE-754 value.  A `float` literal must be rounded once, to nearest
// with ties to even (not double-rounded through a `double` intermediate).
// `strtof` does exactly this.  Returns {value, overflow}; overflow is true when
// the correctly-rounded value is not finite (magnitude ≥ float.MaxValue + ½ ulp).
// fix #5299: errno == ERANGE is deliberately NOT consulted — glibc also sets it
// on underflow, and §4.3 (v0.313) errors only on a non-finite rounding, so
// `5e-324` / `1e-400` / `1e-50f` (subnormal or zero) are in range.
// The `double` overload is provided for callers that need a double result.

// Parses an integer literal (decimal, hex 0x, octal 0o, binary 0b) and returns
// its magnitude. Used to check exit-code overflow (§33.3) for Main(): int.
// §5.1 (#738): defined in ExprTypecheck.cpp; shared with the operand-pair
// constant-narrowing escape (fix #6868).
bool fitsInIntType(long long v, PrimitiveType t);

inline bool intLiteralMagnitude(std::string_view text, unsigned long long& out) {
    int base = 10;
    std::size_t i = 0;
    if (text.size() >= 2 && text[0] == '0') {
        char b = text[1];
        if (b == 'x' || b == 'X') { base = 16; i = 2; }
        else if (b == 'b' || b == 'B') { base = 2; i = 2; }
        else if (b == 'o' || b == 'O') { base = 8; i = 2; }
    }
    std::string digits;
    for (; i < text.size(); ++i) {
        char c = text[i];
        if (c == '_') continue;
        bool isDigit = (c >= '0' && c <= '9');
        bool isHex =
            isDigit || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (base == 16 ? !isHex : !isDigit) break;  // stop at suffix letters
        digits.push_back(c);
    }
    if (digits.empty()) return false;
    errno = 0;
    out = std::strtoull(digits.c_str(), nullptr, base);
    return true;
}

struct FloatLiteralResult {
    float       value;
    bool        overflow;
};
struct DoubleLiteralResult {
    double      value;
    bool        overflow;
};
inline FloatLiteralResult parseFloatLiteralText(const char* text, size_t) {
    char* end = nullptr;
    errno = 0;
    float v = std::strtof(text, &end);
    bool overflow = (end == text) || !std::isfinite(v);
    return {v, overflow};
}
inline DoubleLiteralResult parseDoubleLiteralText(const char* text, size_t) {
    char* end = nullptr;
    errno = 0;
    double v = std::strtod(text, &end);
    bool overflow = (end == text) || !std::isfinite(v);
    return {v, overflow};
}

// per §15.4 (#1174 / #1866): a collection literal's admissible TARGET types are
// a CLOSED list of CONCRETE collections (inline array, `Array`/`OwningArray`,
// `Set`, `Stack`, `Queue`, `LinkedList`, `Dictionary`, and their owning forms,
// or a `FromCollectionLiteral` user type). A collection INTERFACE
// (`IEnumerable<T>`/`IList<T>`/`ICollection<T>`/`IReadOnly*`/…) is NOT on that
// list — it has no concrete backing the literal could be materialized into.
// `isCollectionLiteralInterfaceTarget` recognises a non-admissible interface
// target; `reportCollectionLiteralInterfaceTarget` emits the §15.4 rejection.
// Shared across the call-argument (#1174), string-method (#1174), and
// local-declaration (#1866) positions. `isCollectionLiteralAdmissibleTarget`
// is the positive predicate (concrete target → OK to materialise), used by
// the lambda-body materialisation path (#1825): when a lambda's expression
// body is a collection literal AND its target return type (a typed local /
// call-arg function-typed slot) is a §15.4 admissible concrete target, the
// literal is materialised against the target exactly like the call-arg and
// local-decl paths already do.
// per §15.4 (#2914): `isCollectionLiteralAdmissibleTarget` is ALSO the gate at
// the local-declaration position, which until #2914 asked only the NEGATIVE
// interface question — so every OTHER non-admissible target (`Object`,
// `Object?`, `int`, `string`, a class with no `FromCollectionLiteral`, a bare
// type parameter) walked past it into codegen. `reportCollectionLiteralBadTarget`
// emits the general §15.4 rejection for those; the interface report above stays
// the more specific message for the shape it names.
// per §15.4 (#3031): the predicate ALSO consults the literal's FORM. The
// dictionary-literal form `[k: v, ...]` is admitted only at the dictionary
// family (`Dictionary<K,V>`/`OwningDictionary<K,V>`/`SortedDictionary<K,V>`,
// §15.4 last paragraph); the sequence-literal form `[e1, e2, ...]` is admitted
// at every sequence-shaped target but NOT at the dictionary family. Pre-fix the
// predicate took the target alone, so a dict literal at any sequence-shaped
// target (and vice versa) reached codegen, neither materializer claimed it,
// and the slot was degraded to a zero-initialized value (the #2434/#2491
// `internal:` notes — a silent wrong value, the worse failure mode). The `isDict`
// argument is the literal's `cl->isDict`. The empty-literal carve-out
// (`[]` admitted at every §15.4 collection target, including dictionary —
// the spec lets the target type choose between empty seq and empty dict)
// is handled at the call sites because they already have the literal
// available; the predicate's form-only answer is the right one for sites
// that have ALREADY addressed the empty case independently (the inline-array
// N-element check at ExprTypecheck.cpp:9717 is the existing instance).
bool isCollectionLiteralInterfaceTarget(const TypeRef* t);
bool isCollectionLiteralAdmissibleTarget(const TypeRef* t, bool isDict);
// §15.4 (v0.240): the empty literal carve-out — is `t` on the §15.4 closed
// collection-target list? The empty literal `[]` is admitted at every
// listed target (the target type decides between empty seq and empty dict);
// at every other target (Object, int, a class with no
// `FromCollectionLiteral`, a bare type parameter) the empty literal is
// still rejected with the generic "cannot target" diagnostic (the §15.4
// carve-out sentence: "An empty literal in a non-collection or
// undeterminable context is the usual 'cannot infer target type' compile
// error"). The inline-array case is separate: inline arrays require `≥ 1`
// elements regardless of form/empty status, so this predicate returns
// false for inline arrays and the call sites' emptiness check is
// independent.
bool isCollectionLiteralEmptyAdmissibleTarget(const TypeRef* t);
void reportCollectionLiteralInterfaceTarget(DiagnosticEngine& diags,
                                            SourceLocation loc,
                                            std::string_view ifaceName);
void reportCollectionLiteralBadTarget(DiagnosticEngine& diags,
                                      SourceLocation loc, const TypeRef* target);
void reportCollectionLiteralDictFormBadTarget(DiagnosticEngine& diags,
                                              SourceLocation loc,
                                              const TypeRef* target);
// fix #5882 (§15.4, v0.338; the #6237 limitation): a collection literal
// written directly in the key / element position of a `Dictionary` /
// `OwningDictionary` / `Set` / `OwningSet` whose key / element type is an
// INLINE ARRAY (`d[[1, 2]]`, `d.ContainsKey([1, 2])`, `s.Contains([1, 2])`,
// `[1, 2] in s`). §15.4 admits the literal, but no key-position lowering
// materializes it (codegen's `lowerExpr` returns null for a literal), so each
// such operation compiled to a silently dropped store or a constant
// `0`/`False` result once #5882 made the key generic-backed. Until #6237 lands
// that lowering, report it here with the bind-to-a-local remedy. `member` is
// the called member's name (empty for `in` and the indexer); only the members
// whose first parameter is the key / element are covered. Returns true when
// it reported.
bool reportHashKeyInlineArrayLiteral(DiagnosticEngine& diags,
                                     const TypeRef* containerTy,
                                     const ast::Expr* keyArg,
                                     std::string_view member);

// §27.1.1 (v0.180): exact structural equality of two TypeRefs — the INVARIANT
// fallback for a function-value slot that is not a bare, non-generic
// class/interface reference. Defined in ExprTypecheck.cpp (mirrors
// Resolver::typeRefEqual); shared with ExprTypecheck_Exprs.cpp for the
// §27.3 divergent-return check (#2107).
bool functionSlotTypeRefEqual(const TypeRef* a, const TypeRef* b);

// §14.1 (#1756's lesson, reused by #2926): does `t` mention any of `tpNames`
// ANYWHERE — as itself, a generic argument, an inline-array element, or a
// function parameter/return? Defined in ExprTypecheck_Calls.cpp for the §22.3
// ref/out deferral gate; declared here so the field-initializer check can use
// the SAME superset walk. Answering true only DEFERS a check, so a superset is
// the safe direction — a MISSED mention is what makes a check run against an
// unsubstituted type parameter and false-reject.
bool refOutParamTypeMentionsTypeParam(
    const TypeRef* t, const std::unordered_set<std::string_view>& tpNames);

// fix #3247 / §16.3 (v0.277): `Range<T>`'s T is restricted by the compiler
// to the integer types (byte, sbyte, short, ushort, int, uint, long, ulong)
// and char. The predicate is read by `ExprTC::visitExpr` (the RangeExpr arm
// at ExprTypecheck_Exprs.cpp) AND by `Resolver::resolveType` (the `Range<T>`
// annotation at TypeResolution_Names.cpp) so the admit/reject answer stays
// in lockstep. Lives at namespace scope so the type-resolution pass can
// call it without going through ExprTC.
bool isValidRangeElementType(const TypeRef* ty);
std::string rangeElementTypeName(const TypeRef* ty);

// §19.3 (v0.311, #5171 / #5188): true iff `scrutTy` is a VALUE-shaped
// scrutinee against which a reference-typed pattern is always a compile
// error (the value-vs-reference rejection §19.3 spells out, plus the wider
// #5188 coverage that closes the gaps #1936's predicate left). Covers
// every value primitive (int, bool, byte, char, …, AND the nullable form
// of any — the §7.2 nullable value type), record, enum, choice, inline-
// array, and unit (plus their nullable forms). The reference primitives
// `string` and `Object` (§3.2) are EXCLUDED: matching a reference-typed
// scrutinee against a reference-typed pattern never needs an implicit box
// (§8.6's premise), so the rejection does not fire — `case s of var x:
// string` over `s: string` is the legitimate same-type-always-matches
// shape §19.3/§19.5 admit. A bare type parameter `T` is excluded: the
// per-instantiation reading is the predicate's companion (§12.7 / #5176),
// and the value-vs-reference rejection is not re-applied through a
// substitution (§19.3, v0.310 ruling #5156).
bool isValueScrutineeShapeForTypePattern(const TypeRef* scrutTy);

// §19.3 (v0.311, #5188): true iff `patTy` is a REFERENCE-typed pattern —
// a class, interface, string, Object, or built-in exception. The shape
// matches the `bndIsRefType` half of the #1936 predicate at
// ExprTypecheck.cpp:~21909 (the BINDING-form half, with Object added per
// #5188), so the bare-form predicate at checkTopLevelNamedPattern and the
// binding-form predicate at the typed-binding site agree on the pattern
// classification. Built-in exceptions carry a null `declaration` (they
// resolve as declaration-less Named refs, the same shape codegen's
// isBuiltinExceptionTypeRef recognizes); `nameHint` carries the last name
// part of the pattern's type so the registry can be consulted. Pass an
// empty string when `patTy` is a Primitive — the function returns true
// for string/Object without consulting the registry.
bool isReferenceTypePattern(const TypeRef* patTy, std::string_view nameHint);
// Name-only twin used by the BARE-form predicate in checkTopLevelNamedPattern
// (ExprTypecheck.cpp:2xxx). A top-level NamedPattern carries no TypeRef until
// resolver lookup runs — this overload asks the same question from the bare
// last-segment name: is this name a reference-typed type pattern? Built-in
// reference primitives (string, Object) are handled here too, so the bare
// `case c of Object` form reaches the §19.3/#5188 reject. `ts` is the
// resolved TypeSymbol when one was found in the symbol table (nullptr
// otherwise), allowing the same Class/Interface test the binding-form
// predicate uses.
bool isReferenceTypePatternName(std::string_view name, const TypeSymbol* ts);

// §19.3 / Appendix C.1 (v0.313, #5188): the "different value type" half of
// the value-scrutinee type-pattern reject. True iff `scrutDecl` (the
// scrutinee's DECLARED type) and `patTy` are both concrete value types
// (primitive other than string/Object, unit, inline array, record/enum/choice
// declaration; a nullable form counts as its underlying type; a type
// parameter, a Named with no declaration, never does) and `patTy` is not the
// scrutinee's own type. Shares its decision with the is/is not/as rule
// (§12.7, #5175: valueTypeMismatch5175) so the two stay consistent.
bool valueTypeMismatchForCasePattern(const TypeRef* scrutDecl,
                                     const TypeRef* patTy);
// Diagnostic text for the above, shared by every case-pattern site.
std::string otherValueTypePatternMessage(std::string_view patName);

// fix #7775 (§26.5 rules 1-2, §8.1, v0.350): the declaration-less built-in
// heads an `extension Object` block reaches (§8.1: `Object` is their base;
// rule 2 searches the blocks on the receiver's base types). Each is a head
// whose DECLARED instance surface sema answers by NAME, so rule 1's by-name
// commitment is decided before the extension blocks are consulted:
// `StringBuilder` (stdlib §3.1) and the array-, stack- and queue-backed
// collections (stdlib §4.4, §4.5, §4.11). Definition and the heads left
// out: ExprTypecheck_Calls.cpp.
bool builtinHeadReachesObjectExtension(std::string_view head);

// fix #10513 (§26.5 rule 1, §26.5 rule 2, stdlib §7.1/§7.2, v0.361): the
// §26.5 rule-1 test for a built-in STREAM-class receiver — does the
// receiver's OWN stdlib-declared surface (stdlib §7.1's `Stream`, stdlib
// §7.2's `FileStream`) declare this member name? True for the built-in
// classes only (a user class of the same name keeps its own surface).
//
// fix #10521 (§26.5 rule 1, §26.5 rule 2, §8.1, §8.5, stdlib §2.1 / §7.1 /
// §7.2 / §7.4, v0.361): the CONSOLE STREAM classes (stdlib §7.4's
// `TextReader` / `TextWriter`) join them — the runtime gives each standard
// stream an `Object` view, so an `extension Object` block reaches such a
// receiver and the commitment is needed.
// Definition: ExprTypecheck_Exprs.cpp.
bool builtinIoClassDeclaresMember(const TypeRef* recvTy,
                                  std::string_view member);

// fix #10529 (§26.5 rule 1, §26.5 rule 2, §8.1, §8.7, stdlib §6.1-§6.10 /
// §8.1 / §2.11 / §2.15 / §2.16, v0.361): the §26.5 rule-1 test for a
// built-in HEAP-CLASS receiver — does the receiver's OWN stdlib-declared
// surface declare this member name? True for the built-in classes only (a
// user class of the same name keeps its own surface). Definition:
// ExprTypecheck_Exprs.cpp.
bool builtinHeapClassDeclaresMember(const TypeRef* recvTy,
                                    std::string_view member);

// fix #7756 (§26.5 rules 1-2, v0.355): is `head` a built-in whose DECLARED
// instance surface sema can answer BY NAME — a stdlib §2.5-§2.7 value record
// or a concrete collection head (stdlib §4.4-§4.11, §4.17-§4.19)? Only such a
// head's `builtinClassSym` stub (the TypeRef a static factory or a built-in
// call result carries) is matched against an extension head by name in
// `extensionTargetMatchesReceiver`: rule 2's search may reach a stub-typed
// receiver only where rule 1's by-name commitment can be made first
// (`ExprTC::resolveMemberAccessWithRule1`), or a same-named extension would
// shadow a declared built-in member. Defined in ExprTypecheck_Exprs.cpp.
bool builtinStubHeadHasDeclaredSurface(std::string_view head);

// fix #8012 (stdlib §2.5, §5.1, v0.350): a DECLARED PARAMETER TYPE the
// ONE built-in parameter table's `kinds` bit set cannot express — the
// RECORD types stdlib §2.5's temporal records declare at their member
// parameters (`span: TimeSpan`, `other: DateTime`, `time: TimeOnly`).
//
// The vocabulary the table's bit set is written over names the SCALAR kinds
// and a few NAMED ones; it names no bit for a record, so a position whose
// declared type is one of them carries NO type opinion at all (`kBPTAny`)
// and the §5.1 gate SKIPPED it — `dt.Add(5)`, an `int` at a declared
// `TimeSpan` parameter, COMPILED.
//
// This is the "ONE DECLARED TYPE PER POSITION" spelling #8012 asks for: the
// declared type is NAMED, not bit-coded, and a position's declared OVERLOAD
// SET (stdlib §2.5 declares `DateTime.Subtract(other: DateTime): TimeSpan`
// beside `DateTime.Subtract(span: TimeSpan): DateTime`) is a SET of these.
enum class BuiltinDeclaredType : std::uint8_t {
    None = 0,
    TimeSpan = 1u << 0,
    DateTime = 1u << 1,
    DateOnly = 1u << 2,
    TimeOnly = 1u << 3,
};

// fix #8015 (spec §5.1, v0.350): is `argTy` the standard library's DECLARED
// type `name` — the same DECLARED ENTITY, not a type that merely SHARES THE
// NAME?
//
// A NAME is not an identity: a user's own `record JsonOptions` is a DIFFERENT
// type from the standard library's `JsonOptions`, and admitting the user's
// where the library's is declared hands the callee an object whose layout the
// callee does not expect.
//
// The standard library's built-in types are the compiler's OWN intrinsic
// types: the resolver admits those names to a Named TypeRef with no
// declaration behind it, and where a symbol stands behind one it is the
// compiler's own (no user AST behind it, and no module). A USER's type always
// carries its own TypeSymbol — and an imported one its module — so "the
// standard library's `TimeSpan`" is exactly "a Named type that is not a user
// type's", and a user's `record TimeSpan` is a DIFFERENT ENTITY.
//
// Used on BOTH sides of the call: the MEMBER side
// (`ExprTC::builtinArgAdmitsKind`, ExprTypecheck_Calls.cpp) and the
// CONSTRUCTOR side (`ExprTC::checkBuiltinCtorArgTypes`,
// ExprTypecheck_Exprs.cpp). Defined in ExprTypecheck_Calls.cpp.
bool builtinArgIsDeclaredEntity(const TypeRef* argTy, std::string_view name);

class ExprTC {
public:
    ExprTC(SemaContext& ctx) : ctx_(ctx) {}

    void run(const ast::SourceFile& src);

    // §17.14: the value of a constant expression of any admitted type, at the
    // type sema recorded for it; nullopt when it is not constant, faults or
    // cannot be determined (sema::evaluateConstant). An enum constant has its
    // underlying value. Reports nothing but the `decimal` faults of
    // foldNumConstExprTC. ExprTypecheck_Constants.cpp.
    std::optional<ImportedConstant> constantValueTC(const ast::Expr& e,
                                                    int depth = 0);

private:
    // §22.16 contract-clause static-requires state. The `static` qualifier
    // on a clause demands the proven tier; sema's enforcement fires from
    // the IdentifierExpr handler and from the per-clause walker. The bit
    // is detected by pointer-matching `&e` against
    // `currentMethodDecl_->clauses[i].expr.get()` — only the TOP-LEVEL
    // visitExpr of a clause expression matches, never a recursive visit,
    // so a single guard at the top of visitExpr is sufficient. RAII so the
    // flag is restored on every return path through visitExpr (including
    // the IdentifierExpr branch's many early returns on a bare-name
    // identifier that is itself a clause expression, e.g. the
    // `static requires(myConst)` shape).
    struct ClauseStaticGuard {
        ExprTC* tc;
        bool saved;
        bool entered;
        ClauseStaticGuard(ExprTC* t, const ast::Expr& e);
        ~ClauseStaticGuard();
    };
    // Per-walker scope for identifier lookups inside method bodies (slice 3b).
    struct Scope {
        std::unordered_map<std::string_view, Symbol*> names;
        Scope* parent = nullptr;
    };

    SemaContext& ctx_;
    std::unique_ptr<Scope> moduleScope_;
    Scope* currentScope_ = nullptr;
    // §21.10 (v0.340): a local type's member bodies are checked after the
    // enclosing top-level declaration (so the enclosing body's per-body state
    // is not clobbered), in a scope chain that sees NO local or parameter of
    // the bodies enclosing the declaration. `root` holds only the type names
    // in scope at the declaration (the local type itself and earlier local
    // types); `enclosing` is the set of local/parameter names the rule makes a
    // compile error to name from inside.
    struct DeferredLocalType {
        const ast::LocalTypeDecl* decl = nullptr;
        std::unique_ptr<Scope> root;
        std::unordered_set<std::string_view> enclosing;
    };
    std::vector<std::unique_ptr<DeferredLocalType>> deferredLocalTypes_;
    Scope* localTypeRootScope_ = nullptr;
    std::unordered_set<std::string_view> localTypeEnclosingNames_;
    void drainDeferredLocalTypes();
    Scope* declRootScope() {
        return localTypeRootScope_ ? localTypeRootScope_ : moduleScope_.get();
    }
    bool reportEnclosingLocalNamedInLocalType(const ast::IdentifierExpr& id);
    TypeSymbol* currentType_ = nullptr;
    // §26.1: the ExtensionSymbol whose members are being type-checked, or null
    // outside an extension block. An extension method's params live on the
    // ExtensionSymbol (not on currentType_, which points at the extended type),
    // so paramSymbolsOf consults this when set.
    ExtensionSymbol* currentExtension_ = nullptr;

    // §2.2 v0.164 / #1365: import aliases for the current source file.
    // Mirrors TypeResolution's importAliases_; used in resolveMemberAccess to
    // support `Alias.TypeName.Member` in expression position (§2.7).
    std::unordered_map<std::string, std::string> importAliases_;
    // §2.2 v0.164 / #1365: explicitly-imported module names (dotted) for the
    // current source file. Used for module-prefix resolution (§2.7 rule 2).
    std::unordered_set<std::string> sourceImports_;
    // fix #10540 (§2.7 rule 2, v0.361): this file's OWN module's full dotted
    // name, and the module's own module-level TYPE declarations.
    //
    // §2.7 rule 2: "match the longest dotted prefix of the chain against an
    // imported module's full name (OR THE CURRENT MODULE'S)". The compiler
    // honoured only the imported half, so the current module's own name was
    // never a matchable prefix — and a module cannot import itself (§2.8.1
    // rule 4), so the spelling the rule names could never reach
    // `sourceImports_`.
    //
    // `selfModuleTypes_` is the module's module-level type declarations — the
    // same set the BARE spelling reaches (§2.7 rule 1's "the current module's
    // declarations"), and NOT the method-local types (§21.10 gives those a
    // block extent, not a module extent).
    std::string selfModuleName_;
    std::vector<TypeSymbol*> selfModuleTypes_;
    // §2.2 v0.164 / #1365: bare names ambiguous due to import collision.
    std::unordered_set<std::string> ambiguousImportNames_;
    // fix #5140 (§2.3, v0.309): bare names ambiguous due to a §2.3
    // imported-public-vs-always-available collision. Mirrors the field of
    // the same name in TypeResolution_impl.hpp; populated in the import
    // loop at ExprTypecheck.cpp:207-216. Read in the IdentifierExpr /
    // MemberAccessExpr visitors so the expression-typecheck pass emits the
    // same §2.3 diagnostic the type-resolution pass emits at the type-
    // position use site.
    std::unordered_set<std::string> ambiguousAlwaysAvailableNames_;
    // §26.5 step 2 / §2.5 (#735): the extension blocks reconstructed from the
    // modules this source file `import`s — §26.5 requires the search to cover
    // "the current module AND all imported modules". Populated in run() from
    // SemaContext::importedExtensionsOf for each explicit import (so an
    // artifact loaded but not imported stays invisible, matching the
    // imported-TYPE gating), and searched by lookupExtensionMember alongside
    // the current module's own ExtensionSymbols.
    std::vector<ExtensionSymbol*> importedExtensions_;
    // §26.5 rule 4 (#1307): the defining module (dotted name) of each entry in
    // `importedExtensions_`, captured at the same population site — an
    // ExtensionSymbol carries no module-name field of its own (unlike a
    // TypeSymbol registered under ctx_.importedTypesOf), so the ambiguity
    // diagnostic's "defining module" fact for an imported candidate has
    // nowhere else to come from. A local (current-module) candidate's module
    // is ctx_.module()->name; this map covers only the imported ones.
    std::unordered_map<ExtensionSymbol*, std::string> importedExtensionModule_;
    // §2.7 v0.164 / #1365: maps a MemberAccessExpr* → dotted module name when
    // that expression resolves to a partial module-name prefix in expression
    // position (e.g. `BankingApp.Transactions` in `BankingApp.Transactions.Calc`).
    // Lets the next MemberAccess level detect the complete module name.
    std::unordered_map<const ast::MemberAccessExpr*, std::string> partialModulePaths_;
    // fix-forward #6079 (§2.2 Aliases, §2.7 rule 1, v0.338): the alias a
    // normalizeAliasQualifiedBuiltinHead rewrite dropped (`T` of `T.Task`),
    // keyed by the bare IdentifierExpr that replaced the qualified head, so a
    // diagnostic about that head can still name the qualifier as written.
    std::unordered_map<const ast::IdentifierExpr*, std::string>
        aliasQualifiedBuiltinAlias_;

    // §12.7 flow narrowing. When `if x is T` (or the else branch of
    // `if x is not T`) narrows a simple variable `x` to `T`, an entry maps the
    // variable's resolved symbol (a LocalSymbol or ParameterSymbol) to the
    // narrowed TypeRef for the duration of the controlled block. An
    // IdentifierExpr that resolves to a narrowed symbol takes the narrowed type
    // in place of its declared one, so member access on it resolves against `T`
    // (`resolveMemberAccess` reads the target's exprType first). The map is
    // saved/restored around each controlled block so narrowing never leaks past
    // it; a reassignment of `x` inside the block drops its entry from that point
    // (re-widening to the declared type).
    std::unordered_map<Symbol*, TypeRef*> narrowings_;

    // §7.4 / §8.4 nullability flow-narrowing (issue #418). The set of simple
    // variables (LocalSymbol / ParameterSymbol) statically known to be non-null
    // at the current program point. A symbol is added when a null test proves
    // it non-null (`if x <> null` then-block, `if x = null` else-block, the
    // matching `is not null` / `is null` forms, an early-return `= null` guard),
    // when a non-null value is assigned to it, and on the all-paths join of an
    // if-statement; it is removed when a (possibly-)null value is assigned. The
    // §7.4 member-access gate consults this set: a bare member access on a
    // nullable simple variable NOT in this set is rejected. Unlike `narrowings_`
    // this does NOT rewrite the variable's exprType — the declared (nullable)
    // type is preserved so codegen's nullable-value layout logic (the tagged
    // {hasValue; payload} representation of `record?`/`int?`) stays correct.
    // Block-scoped the same way `narrowings_` is (saved/restored per block).
    std::unordered_set<Symbol*> nullNarrowed_;

    // §7.11 / §6.6 (issue #4930): init-narrowing. Separate from `nullNarrowed_`
    // because init-narrowing (a non-null literal assigned to a nullable local)
    // proves the local is non-null for member access purposes (§6.6) but NOT for
    // the §7.11 operator non-lift gate. The latter only admits null-test
    // narrowing (`if a <> null then`). Tracked separately so that
    // `isKnownNonNull(sym, initNarrow)` can be called with initNarrow=false to
    // exclude init-narrowing from the §7.11 gates while still counting it for
    // member access. Cleared on reassignment (like nullNarrowed_).
    std::unordered_set<Symbol*> initNarrowed_;

    // §7.4 (v0.214, #2085 redone per #2116): flow-narrowing facts for nullable
    // `readonly` fields. Spec §7.4 (v0.214): "A nullable `readonly` field —
    // instance or `static` — participates in flow narrowing … The tracked shape
    // is exactly one field off an admitted root — `this._f`, `TypeName._s`, or
    // `local._f` where `local` is itself narrowing-tracked; a fact rides its
    // root (reassigning `local` drops it), and any non-final field segment makes
    // a path non-trackable."
    //
    // DETERMINISM-BY-CONSTRUCTION (#2116 redo requirement). The #2085 landing
    // keyed facts on raw (Symbol*, FieldSymbol*) pointers in a pointer-ORDERED
    // std::set; it was reverted for concurrency-nondeterministic wrong-result
    // flakes under the 8-way sharded ASan gate. This redo stores NO pointers in
    // the fact set at all:
    //   * A fact is a pair of DENSE INTEGER ids `(rootId, fieldId)`. rootId 0
    //     is the ambient root (`this` / bare instance field / `base` / a
    //     static field through its type name or bare); a local/parameter root
    //     gets a per-run dense id from `narrowFactIds_` below. fieldId is the
    //     FieldSymbol's dense id.
    //   * Ids are handed out lazily, in FIRST-TRACKING-USE order — a pure
    //     function of the single-threaded, source-ordered AST walk. Two runs of
    //     the same input assign identical ids regardless of address layout.
    //   * The container is a std::set over integer pairs, so even its ITERATION
    //     order is address-independent; and every consumer decision (gate
    //     membership, root-drop, mutable-capture drop, branch/loop/arm
    //     intersection joins) is additionally order-independent set algebra.
    //   * `narrowFactIds_` is pointer-KEYED but access is find/emplace only —
    //     it is NEVER iterated (auditable by inspection of narrowFactIdOf /
    //     narrowFactIdIfTracked, its only accessors).
    //
    // Fact lifetime (§7.4 v0.214): "outside its construction window (§22.8's
    // single-assignment rule) a `readonly` field has no writer on any path,
    // through any alias, so no call, `await`, or closure can invalidate a fact
    // about its value" — hence ambient-rooted (rootId 0) facts are never
    // invalidated. A `local._f` fact rides its ROOT: reassignment (`:=`/`??=`),
    // ref/out passing, and the §7.4 mutable-capture regime drop it, mirroring
    // `nullNarrowed_`. "The rule does not apply inside the declaring type's
    // constructors, field initializers, static constructor, or static field
    // initializers (the assignment window)" — narrowFromFieldNullTest applies
    // the carve-out at establishment. Saved/restored/joined like
    // `nullNarrowed_` through the if-statement walk, plus (unlike the legacy
    // local set — see the pre-existing holes filed from this lane) reset at
    // elif-condition visits, per-case-arm, and across lambda-body boundaries
    // (#2113 closed for THIS set).
    std::set<std::pair<std::uint32_t, std::uint32_t>> fieldNarrowed_;

    // §7.4 / #2116: identity → dense-id table for the fact keys above, plus the
    // reverse (dense id → symbol) vector used when a local-rooted fact must be
    // matched against the mutable-capture name set. Insert-only for the run;
    // never iterated; never cleared (ids stay valid across method bodies —
    // facts themselves are method-local via runMethodBody's clear).
    std::unordered_map<const Symbol*, std::uint32_t> narrowFactIds_;
    std::vector<const Symbol*> narrowFactIdSyms_;  // [id] → symbol; [0] = null

    // §7.4 / #2116 (pre-gate review): monotone counter bumped whenever a
    // runtime DROP EDGE removes a readonly-field fact (dropFieldFactsRooted,
    // invalidateCapturedNarrowings). The try-statement walk compares it across
    // the body/arm visits: a try body can be interrupted at ANY point, and an
    // exit-state intersection is blind to an interior drop that a later
    // re-establishment masks (drop `a`, throw window, re-guard `a._f` — the
    // exit state carries the fact the interrupted path lost). If no drop edge
    // fired, entry facts are valid at every interrupt point; if one fired,
    // only ambient facts (never droppable) are. A pure function of the
    // single-threaded walk — no determinism impact.
    std::uint64_t fieldFactDropEpoch_ = 0;

    // fix #6673 (§7.4 "How narrowing is invalidated", §31.2, v0.339): the
    // local-set counterpart of the drop epoch above, kept per symbol. Each open
    // `try` region pushes a log; every invalidating form (narrowOnAssignment's
    // nullable store, a `ref`/`out` argument, invalidateCapturedNarrowings)
    // records into EVERY open log. A catch arm or the `finally` can be entered
    // from any point of the region it guards, so an entry fact the region
    // invalidated anywhere does not hold there, even when a later store
    // re-established it before the region's end (`s := null; Boom(); s :=
    // "y";` — the exit-state intersection cannot see that). A lambda body's
    // visit hides the open logs: its stores run when the lambda is invoked,
    // which `capturedKill` accounts for at the call. Insertion-only sets read
    // by membership: no iteration-order dependence (#2116).
    //
    // fix #6730 (§7.4 *Narrowing across `try`*, §12.7, v0.340): `typeSyms` is
    // the §12.7 type-fact counterpart. Any store to a carrier (whatever the
    // value's nullability) and a `ref`/`out` argument invalidate its type
    // fact, so they are recorded apart from `syms`, which records only the
    // stores that invalidate a null fact.
    struct NarrowKillLog {
        std::unordered_set<Symbol*> syms;
        std::unordered_set<Symbol*> typeSyms;   // #6730
        bool capturedKill = false;   // a call that can reach a capturing closure
    };
    std::vector<NarrowKillLog> narrowKillLogs_;
    void noteNarrowKill(Symbol* s) {
        for (auto& l : narrowKillLogs_) l.syms.insert(s);
    }
    void noteTypeKill(Symbol* s) {   // #6730
        for (auto& l : narrowKillLogs_) l.typeSyms.insert(s);
    }
    bool narrowKilledIn(const NarrowKillLog& log, Symbol* s) const;
    // Erase from `set` every symbol `log` records as invalidated.
    void eraseNarrowKills(std::unordered_set<Symbol*>& set,
                          const NarrowKillLog& log) const;
    // #6730: erase from `types` every type fact `log` records as invalidated
    // (a carrier's own entry, and the pending #6083 records keyed for it).
    void eraseTypeKills(std::unordered_map<Symbol*, TypeRef*>& types,
                        const NarrowKillLog& log) const;

    // §7.4 (v0.182, #1566): the set of local/parameter NAMES that are "mutably
    // captured" — assigned, or passed `ref`/`out`, anywhere inside ANY lambda of
    // the enclosing method body. Computed once per body (computeMutablyCaptured)
    // at the start of `runMethodBody`; the spec's rule is deliberately syntactic
    // and conservative (any lambda in the body counts, whether or not it escapes,
    // so no escape analysis is needed). While such a local is narrowed non-null,
    // any operation inside the controlled block that can transfer control to user
    // code — a call, a function-value invocation, a constructor, or an `await` —
    // may run the capturing closure and null the local, so it drops the narrowing
    // (invalidateCapturedNarrowings). Keyed by name (string_view into the stable
    // source text); matched against a narrowed symbol's `name`. Empty in the
    // common case, which makes the per-op invalidation a cheap no-op.
    std::unordered_set<std::string_view> mutablyCapturedNames_;

    // fix #8099 (§7.4, v0.355): the CALLS whose CALLEE read was known
    // non-null at the moment the callee was read.
    //
    // §7.4's mutably-captured bullet keeps "straight-line check-then-use of
    // a captured local" accepted — verbatim: "Straight-line check-then-use
    // of a captured local (`if x <> null then x.M(); end;` — no call
    // *between* the test and the use) remains accepted." The MEMBER-ACCESS
    // path reads the callee's narrowing during the callee's own visit,
    // which is BEFORE `invalidateCapturedNarrowings` drops the
    // mutably-captured locals' facts at the enclosing call. The
    // function-VALUE callee path had no such early read: `typeCall` runs
    // after the drop, so a guarded invocation through a captured function
    // value was refused. This set carries the early read to the §7.4 gate
    // in `typeCall`. Keyed by the call node (each AST node is visited once,
    // so an entry cannot be stale); cleared with the other flow facts at the
    // start of each body.
    std::unordered_set<const ast::CallExpr*> calleeReadNarrowed_;

    // §22.5 (issue #1160): while type-checking parameter i's default-value
    // expression, that parameter and every parameter declared AFTER it are out
    // of scope — a default may read only EARLIER parameters. This set holds the
    // forbidden (self-and-later) parameter symbols for the default currently
    // being checked; it is empty outside that window. `lookupName` consults it
    // and records the offending name in `forwardParamRef_` so `runMethodBody`
    // can report the §22.5 error at the default expression.
    std::unordered_set<Symbol*> forbiddenForwardParams_;
    std::string forwardParamRef_;

    // issue #484 / §14.2: the MethodDecl currently being type-checked, or null
    // when outside a method body. Used by resolveMemberAccess to walk the
    // method's generic constraints when the receiver is a type parameter —
    // `x: T` where T has `where T: ISome` requires dispatching through the
    // constraint's member set, not the (null) declaration of T's TypeRef.
    const ast::MethodDecl* currentMethodDecl_ = nullptr;

    // §21.1 (#5370 / §23.3 / §23.4, v0.314): true while visiting a setter
    // body where the implicit `value` param IS exempt from the duplicate-local
    // check. This is ONLY true for regular property setters (not indexers)
    // with no explicit SetterParamSpec written — Appendix B / §23.3 lets the
    // setter body redeclare `value`. For indexer setters, the implicit value
    // is NOT exempt (§23.4: indexer params, and indexer setter value, are all
    // in the parameter clause). Also false for explicit setter params
    // (e.g. `set(x)` — those ARE in the parameter clause and shadowing them
    // IS rejected).
    bool setterImplicitValueExempt_ = false;

    // §11.8 (v0.176, #807): while visiting a MemberAccessExpr's TARGET child,
    // this points at that target node. It lets the IdentifierExpr handler
    // recognize `T` in `T.Member(...)` — a type-parameter receiver — and mark
    // it with a GenericParamSymbol instead of reporting "unresolved
    // identifier". A bare `T` in any other expression position keeps today's
    // error. Saved/restored around each target visit.
    const ast::Expr* maTargetHint_ = nullptr;
    // fix #5186 (§8.1 / §3.4, v0.311; stdlib §2.13): while visiting a
    // MemberAccessExpr's TARGET child, the MEMBER name the OUTER access is
    // asking about (`System.Object.member`, `System.Type.member`). Read by
    // the IdentifierExpr handler to recognize `System` (the dotted prefix
    // of the §3.4 reserved chain head) when the outer member is one of the
    // two §3.4-reserved primitive names; without it, a bare `System` in any
    // other expression position is correctly rejected as unresolved. A
    // `System` identifier used as the target of a chain head for a member
    // name OTHER than `Object` / `Type` (`System.Foo.member`) does NOT
    // match the hint and the ordinary "unresolved identifier `System`"
    // diagnostic still fires — the hint is name-specific. Empty outside a
    // chain-head-target visit. Saved/restored around each target visit.
    std::string_view maTargetHintMember_;
    // §27.6 (v0.184): while visiting a CallExpr's *callee* child, this points at
    // that callee node. resolveMemberAccess consults it to tell a primitive-
    // intrinsic static member that is the DIRECT callee of a call (`int.Parse(s)`
    // — typed as its scalar result, dispatched by member/receiver in typeCall)
    // from one used as a BARE method reference (`strings.Select(int.Parse)` —
    // typed as the function value `(string) -> int` per §27.6). Identity-based
    // (the specific callee node), so a stale value never yields a false positive.
    // Saved/restored around each callee visit.
    const ast::Expr* calleeOfCallCtx_ = nullptr;
    // fix #10530 (§26.5 rule 2, §27.6, v0.361): the CALL CALLEES whose
    // unknown-member refusal was DEFERRED to the call layer — the member
    // accesses the call layer may answer with its own RICHER diagnostic ("no
    // member `M` on `R`; documented surface: ..."), so the two must not both
    // speak at one site. Identity-based (the member-access node), so a nested
    // call cannot disturb another call's entry; pushed by the member-access
    // layer and consumed by the call layer's own ask.
    std::vector<const ast::MemberAccessExpr*> deferredUnknownBuiltinCallees_;
    // fix #8360 (§26.5 rule 2 / §27.6, v0.361): the MEMBER ACCESSES whose
    // receiver NAMES A TYPE and whose member name has a STATIC overload — the
    // accesses §26.5 rule 2 resolves against the type's static members, so
    // the §22.6 overload resolution over them must rank the STATIC overloads
    // only (§27.6: "Where `T` declares both a static member and an instance
    // method named `M`, `T.M` therefore reads the static member").
    //
    // Identity-based (the member-access node), so a stale entry never yields
    // a false positive, and NESTED accesses cannot disturb each other: the
    // resolution reads the set by the call's own callee node.
    std::unordered_set<const ast::Expr*> typeNameStaticRefs_;
    // fix #8360 (§26.5 rule 2 / §27.6, v0.361): does this access read a
    // STATIC member through a type name? (See `typeNameStaticRefs_`.)
    bool typeNameReadsStaticMember(const ast::Expr* e) const {
        return e && typeNameStaticRefs_.count(e) != 0;
    }
    // fix #2328 (§26.5, v0.236): the call-site arity the currently-being-
    // visited MemberAccessExpr belongs to (its enclosing CallExpr's argument
    // count, when there is one). -1 means "no call context" — a bare-
    // reference access (a method reference, a property read, etc.), which
    // leaves `lookupExtensionMember`'s arity filter un-applied. `+N` means
    // "this access is the callee of a `M(...)` call with N args" — the
    // lookup filters out any same-named extension member whose parameter
    // list has a different arity, BEFORE the §26.5.1 specificity ranking,
    // so the per-call arity check that `checkCallArity` performs for
    // ordinary methods happens in the same place for extensions and the
    // user never sees a bogus §26.5 rule-4 ambiguity on a wrong-arity
    // call. Saved/restored around each callee visit (a nested call sets
    // the OUTER arity while the inner call's own arity is in flight).
    std::ptrdiff_t currentCallArity_ = -1;
    // fix #7967 (§26.5.1, v0.355): the CALL EXPRESSION the currently-being-
    // visited MemberAccessExpr belongs to (its enclosing CallExpr, when there
    // is one). The §26.5.1 APPLICABILITY filter the stdlib §5 block's
    // candidate is subject to reads the call's ARGUMENT types — "extension
    // members of the called name that match the call's arity and argument
    // types" — and the arguments are visited AFTER the callee's member access
    // is resolved, so the ranking site has no other handle on them. Null
    // means "no call context" (a bare reference / a property read), which
    // leaves the argument-type filter un-applied — the sound direction: a
    // candidate that MIGHT apply is never dropped.
    // Saved/restored around each callee visit, exactly as `currentCallArity_`.
    const ast::CallExpr* currentCallExpr_ = nullptr;
    // fix #7967 (§26.5.1, v0.355): is the stdlib §5 LINQ overload `name` at
    // `arity` APPLICABLE for the call in flight? The two filters §26.5.1
    // names: the block-level `where` clause satisfied by the receiver's
    // inferred element type, and the call's argument types matching the
    // overload's parameter shape. `elemTy` is the receiver-substituted
    // `IEnumerable<T>` element type (null = unknown → the candidate is
    // KEPT); `whereClause` is the §5 overload row's `where` string.
    bool stdlibLinqCandidateApplicable(std::string_view name,
                                       std::ptrdiff_t arity,
                                       const TypeRef* elemTy,
                                       const std::string& whereClause);
    // fix #8180 (stdlib §5.1, spec §14.2 *Interface conformance*, v0.355):
    // does the element type `elem` PROVABLY fail `T: IComparable<T>`? ONE
    // verdict read by the §5.1 `Min()`/`Max()` gate and by the §26.5.1
    // applicability filter, so the two never disagree. `false` means
    // "conforms OR cannot be decided here" (the candidate is KEPT).
    // Defined in ExprTypecheck_Calls.cpp beside the gate.
    bool linqIComparableProvablyViolated(const TypeRef* elem) const;
    // fix #8181 (spec §14.2 *A type parameter as the type argument* /
    // *Interface conformance* rule 6, §26.5.1, v0.355): is `elem` a type
    // parameter IN SCOPE that carries NO `where` constraint at all? Such a
    // parameter guarantees no conformance and no derived property, so a §5
    // block's `where T: …` clause is PROVABLY unsatisfied at it.
    bool linqElemIsUnconstrainedTypeParam(const TypeRef* elem) const;
    // fix #8266 (stdlib §5.1, spec §3.6 rule 2 / §14.2, v0.355): is `elem` a
    // bare, non-nullable type parameter IN SCOPE (the receiver's element in a
    // generic body)? The no-selector `Sum(): owned T` / `Min(): T` /
    // `Max(): T` over such an element returns that parameter, not `int`.
    // Defined beside `linqElemIsUnconstrainedTypeParam`.
    bool linqElemIsInScopeTypeParam(const TypeRef* elem) const;
    // fix #8688 (stdlib §5, spec §3.6 rule 2 / §14.2, v0.357): the result
    // type `U` of the SELECTOR form `Sum<U>(selector: (T) -> U): owned U`,
    // read off the typed selector lambda -- a bare type parameter in scope,
    // or a non-nullable numeric primitive the selector returns exactly. Null
    // for any other shape (the caller keeps its own handling). Read by the
    // concrete-collection, lazy, vtable-backed and `string` receiver arms of
    // typeCall so they cannot drift. Defined beside
    // `linqElemIsInScopeTypeParam`.
    TypeRef* linqSelectorSumResult(const ast::CallExpr& ce);
    // fix #8730 / #8691 / #8690 (stdlib §5, spec §14.2 / §27.6, v0.359): the
    // selector's RESULT type `U` (lambda or method group), the shared
    // conformance verdict for a SELF-bounded builtin interface (`INumber`),
    // and the diagnostic gate for a `U` that PROVABLY fails the selector
    // aggregates' bound (`true` = reported, once per call). Defined beside
    // `linqSelectorSumResult`.
    TypeRef* linqSelectorResultOf(const ast::CallExpr& ce);
    bool linqConformsToSelfInterface(const TypeRef* e, TypeSymbol* ifaceSym);
    bool linqSelectorUnsatisfied(const ast::CallExpr& ce, const TypeRef* u,
                                 std::string_view m);
    std::unordered_set<const ast::CallExpr*> linqSelectorGateReported_;
    // fix #10936 (stdlib §5, spec §27.3, v0.376): the LAMBDA LITERALS whose
    // return type could NOT be inferred — §27.3's "a block-bodied lambda with
    // no target type has divergent `return` types — its return type cannot be
    // inferred".
    //
    // Such a lambda has NO return type: the compiler has already said so, and
    // the type it carries (the first `return`'s type) is a placeholder the
    // compiler itself disclaims. A gate that reads the key's type must
    // therefore stay UNDECIDED — it must not add a second, untrue "the key
    // does not implement `IComparable`" on top of the inference error
    // (the §5 ORDERING gate's shape; the §5 SELECTOR gate's own nullable arm
    // is pre-existing and keeps its wording).
    std::unordered_set<const ast::Expr*> divergentReturnLambdas_;
    // fix #9471 (stdlib §5 / §5.1, spec §14.2 *Interface conformance* rule 4
    // / §10.5, v0.360): does the ENUM `elem` conform to `IComparable<elem>`
    // (the self-recurrent bound an enum satisfies only by LISTING
    // `IComparable<Self>`)? And the SELECTOR `Min`/`Max`'s `U:
    // IComparable<U>` gate — `true` means the call was REFUSED (a diagnostic
    // was reported, once per call). Defined beside `linqSelectorUnsatisfied`
    // in ExprTypecheck_Calls.cpp.
    bool enumSelfComparable(const TypeRef* elem);
    // fix #10936 (stdlib §4.4 / §4.5 / §5 / §2.8, spec §14.2 *Interface
    // conformance* / §14.1, v0.376): does `elem` satisfy the bound
    // `T: IComparable<T>`? THE ONE verdict — the §4.4 / §4.5 `Sort()` /
    // `Sorted()` gate reads it, so that gate's answer is unchanged.
    // Defined in ExprTypecheck_Calls.cpp beside `enumSelfComparable`.
    bool typeSatisfiesSelfComparable(const TypeRef* elem);
    // fix #10936 (stdlib §5 / §2.8, spec §14.2 *Interface conformance* rules 1
    // and 3, v0.376): the §5 FAMILY's answer to the same bound — the §4.4 chain
    // above PLUS the RECORD family (`userRecordComparableAtInstance`), which is
    // the verdict the §5.1 `Min()` / `Max()` gate reads for a record. The §5
    // ORDERING operators' `TKey: IComparable<TKey>` key gate and the §5
    // selector `Min<U>` / `Max<U>` gate read THIS one, so the two §5 gates
    // cannot disagree with each other. Defined beside
    // `typeSatisfiesSelfComparable` in ExprTypecheck_Calls.cpp.
    bool typeSatisfiesSelfComparableForLinq(const TypeRef* elem);
    bool linqSelectorComparableUnsatisfied(const ast::CallExpr& ce,
                                           std::string_view m);
    bool linqNoSelectorEnumNotComparable(const ast::CallExpr& ce,
                                         std::string_view m,
                                         const TypeRef* elem);
    // fix #9561 (stdlib §5.1, spec §2.19 / §14.2, v0.360): the no-selector
    // `Sum()`'s `where T: INumber<T>` bound at the receiver's ELEMENT type --
    // `true` means the call was REFUSED (a diagnostic was reported). Read by
    // the concrete, lazy and vtable-backed receiver arms alike.
    bool linqNoSelectorSumNotNumber(const ast::CallExpr& ce,
                                    const TypeRef* elem);
    // fix #8198 (spec §14.2 *A type parameter as the type argument* /
    // *Interface conformance* rule 6, §26.5.1, v0.355): is the §5 block's
    // `where` clause PROVABLY unsatisfied at the element type `elem` — a type
    // parameter IN SCOPE whose own DECLARED constraints do not GUARANTEE the
    // clause? `true` means the clause cannot hold (the §5 candidate is NOT
    // applicable); `false` means "satisfied OR cannot be decided here" (the
    // candidate is KEPT — the sound direction). Defined beside
    // `linqElemIsUnconstrainedTypeParam` in ExprTypecheck_Calls.cpp.
    bool linqElemTypeParamClauseUnsatisfied(const TypeRef* elem,
                                             std::string_view clause);
    // fix-forward #8181 (spec §14.2 *Constraints on overrides and interface
    // implementations*, v0.355): may the current METHOD's type parameter `n`
    // carry a constraint INHERITED from a method it overrides or implements
    // (the recommended spelling omits the `where` clause)? Defined beside
    // `linqElemIsUnconstrainedTypeParam` in ExprTypecheck_Calls.cpp.
    bool currentMethodTypeParamMayInherit(std::string_view n) const;
    // fix #7967 (§26.5.1, v0.355): is the argument a FUNCTION value? The
    // three-valued answer the §5 overload's `(T) -> …` parameter needs; see
    // `stdlibLinqCandidateApplicable`'s header in ExprTypecheck.cpp.
    enum class LinqArgFunctionShape { IsFunction, NotFunction, Unknown };
    LinqArgFunctionShape linqArgFunctionShape(const ast::Expr* arg);
    // fix #6529: keep-alive for the synthetic `.`-form calls typeCall builds to
    // type a built-in / LINQ `?.` call (their exprType entries are keyed on the
    // node addresses, which must outlive the pass).
    std::vector<std::unique_ptr<ast::CallExpr>> nullCondBuiltinSynth_;
    // fix #7778: the same keep-alive for the synthetic `.` accesses
    // resolveNullCondMember builds to type a bare `?.` property read on a
    // builtin time value record (`DateTime?`.Year, ...).
    std::vector<std::unique_ptr<ast::MemberAccessExpr>> nullCondBuiltinMemberSynth_;
    // fix #6070 (§7.5, v0.357): keep-alive for the synthetic `.`-spelled
    // TWINS the §7.5 CHAIN CONTINUATION builds — the `.` form of the `?.`
    // segment (which answers the segment's OWN declared type), the `.` form
    // of the continuation itself, and the synthetic CALL that carries the
    // continuation's arguments. Their exprType entries are keyed on the node
    // addresses, which must outlive the pass (the #6529 discipline).
    std::vector<std::unique_ptr<ast::MemberAccessExpr>> nullCondChainSynth_;
    std::vector<std::unique_ptr<ast::CallExpr>> nullCondChainCallSynth_;
    // fix #6070 (§7.5, v0.357): the `?.` SEGMENT's own declared type, keyed
    // on the `?.` node. The member-access site and the call site both ask
    // for it (the call site's twin call needs the same answer), so it is
    // computed ONCE.
    std::unordered_map<const ast::NullCondMemberExpr*, TypeRef*>
        nullCondSegmentOwnTypes_;
    // §11.8: one synthesized GenericParamSymbol marker per type-parameter
    // name, attached as the exprSymbol of a `T` member-access receiver so
    // resolveMemberAccess (and codegen) can identify the receiver kind.
    std::unordered_map<std::string_view, GenericParamSymbol*> typeParamMarkers_;
    // fix #8618 (spec §14.2, v0.357): one synthesized TypeRef per
    // type-parameter NAME, for the parameter a bare-parameter TypeRef is
    // identified by when no AST site in this scope spells it. Keyed on the
    // name; the TypeRefs are owned by the SemaContext (whole-compilation
    // lifetime), like every other ref here.
    std::unordered_map<std::string_view, TypeRef*> typeParamTypeRefs_;
    // §11.8: is `name` a declared generic type parameter of the enclosing
    // method, type, or (fix #3617-family drain, R10) extension block?
    bool isInScopeTypeParam(std::string_view name) const;
    // §26.4 / #3083: does `target`'s argument list bind `name` as a
    // block-level extension type parameter (a bare single-segment
    // non-nullable identifier in one of `target`'s generic-argument
    // positions, at any nesting depth)? Promoted from an ExprTypecheck.cpp
    // file-static (fix #3617-family drain, R10) to a member so
    // ExprTypecheck_Calls.cpp's copies of the same "is this name an in-scope
    // type parameter" question can share it instead of re-deriving a second
    // walk of `ast::Type::genericArgs`.
    bool isExtensionTargetTypeParam(const ast::Type& target,
                                    std::string_view name) const;
    // §11.8: the cached marker symbol for an in-scope type-parameter name.
    GenericParamSymbol* typeParamMarker(std::string_view name);
    // fix #8596 (§7.7, §6.6, §7.10, v0.357; owner ruling on #8596): is `t`, the
    // declared type of a `??` / `??=` left operand, PROVABLY non-nullable? A
    // nullable type is not; a type parameter counts as possibly nullable
    // (§7.10: "treated conservatively as possibly nullable") unless a `where`
    // clause on it (`notnull`, `class`, `value`, or a type bound -- §14.2,
    // §7.10) makes it non-nullable; every other type, and an unresolved one
    // (`Kind::Error`), is decided by its own `nullable` flag / skipped.
    bool coalesceLeftIsNonNullable(const TypeRef* t) const;
    // fix #8596: the typing and the warning a `??` / `??=` draws for a left
    // operand of non-nullable (or possibly-nullable type-parameter) type `lt`:
    // the right operand `rt` (the expression `rhs`) must convert to `lt` or to
    // `lt?` (§7.7 *Typing*, "types exactly as it would for a left operand of
    // type `T?`"), and a PROVABLY non-nullable left operand draws a warning
    // (§7.7 *Evaluation*: the right operand is never evaluated). `isAssign`
    // selects the `??=` wording.
    void checkCoalesceNonNullableLeft(TypeRef* lt, const ast::Expr* rhs,
                                      SourceLocation leftLoc, bool isAssign);
    // §11.8: search the enclosing method's constraints (then the enclosing
    // type's) for a `where <paramName>: I<...>` bound whose interface declares
    // a static OPERATOR member matching `op` with two parameters of the
    // interface's own recurrence parameter. Returns the interface's operator
    // MethodSymbol and stores the bound's instantiation TypeRef in *outBound.
    //
    // fix #11470 (§25.2 *Type-parameter operands*, §11.8, v0.377): the OTHER
    // operand need not be the type parameter. §25.2: "for an operand whose
    // static type is a type parameter `T`, the candidate set is drawn from
    // the static-interface constraints on `T` (§11.8): the `static operator`
    // members those interfaces declare, MATCHED IN ORDER AS ABOVE and bound
    // at instantiation to the conforming type's own declarations" — so the
    // operator's parameter at the type-parameter operand's position is the
    // interface's own recurrence parameter, and the parameter at the OTHER
    // position matches the other operand. `otherArg` is that other operand
    // (null when BOTH operands are the type parameter, where the §2.19 shape
    // `static operator +(a: T, b: T)` is the only admitted one); `tpPos` says
    // which side the type parameter is on (0 = left, 1 = right).
    MethodSymbol* findConstraintStaticOperator(std::string_view paramName,
                                               std::string_view op,
                                               TypeRef** outBound,
                                               const ast::Expr* otherArg = nullptr,
                                               std::size_t tpPos = 0);
    // §11.8: enumerate the `type`-kind constraint bounds declared for
    // `paramName` (method constraints first, then the enclosing type's),
    // invoking `fn` with each resolved bound TypeRef until it returns true.
    //
    // fix #7086 (§14.2, v0.340): `includeDeclarationless` widens the walk to
    // the bounds that carry NO declaration — the eight builtin COLLECTION
    // interface heads (stdlib §4.1, §4.2, §4.12, §4.13), which have no
    // TypeSymbol and therefore no member table. The DEFAULT walk skips them
    // because every one of its callers reads `ctr->declaration`; the widened
    // walk is for the caller that asks a NAME question over the stdlib's
    // documented collection surface instead (see `constraintCollectionView`).
    bool forEachConstraintBound(std::string_view paramName,
                                const std::function<bool(TypeRef*)>& fn,
                                bool includeDeclarationless = false);
    // fix #8618 (spec §14.2 *Constraints on overrides and interface
    // implementations*, v0.357): the INHERITED constraint set of the current
    // METHOD's own type parameter — the set an `override` or an interface
    // implementation takes when it OMITS its `where` clause.
    //
    // §14.2: "An `override` of a generic method, and a method implementing a
    // generic interface method ..., inherits the overridden or implemented
    // declaration's constraints. Omitting the `where` clauses is the
    // recommended spelling and means exactly the inherited set"; and "the
    // inherited set is read under the implemented interface's or overridden
    // base's substitution, its method type parameters renamed positionally".
    //
    // `forEachConstraintBound` above reads the AST-WRITTEN clauses only, so
    // for the recommended spelling it yields nothing — the inherited set was
    // invisible to every consumer of that walk. This walk yields the
    // inherited set instead: the overridden base method's or the implemented
    // interface method's own clause at the SAME POSITION of the method's
    // type-parameter list, with the inherited declaration's method type
    // parameter RENAMED to the current method's.
    //
    // The declaration it inherits from is found through the RESOLVER's own
    // witness tables (the relation the compiler recorded), never by a
    // name-and-arity guess: an `override` through
    // `SemaContext::interfaceWitnesses(overridingMethod, baseMethod)`, an
    // interface IMPLEMENTATION through
    // `SemaContext::interfaceWitnesses(type, interfaceMember)`. Defined in
    // ExprTypecheck.cpp beside `forEachConstraintBound`.
    bool forEachInheritedConstraintBound(
        std::string_view paramName,
        const std::function<bool(TypeRef*)>& fn);
    // fix #8649 (spec §14.2 / §14.1, v0.357): ONE inherited constraint set of
    // a method's type parameter — the clause of one declaration the method
    // overrides or implements (directly, or through a chained omission), read
    // under `subst`: the class/interface substitution along the base path,
    // then the positional rename of that declaration's method type parameters
    // to the inheriting method's. `clause` (a local declaration) or `imported`
    // (an imported one's side-table entry) is set; neither means the chain
    // reached a declaration that constrains the parameter by nothing.
    struct InheritedConstraintSet {
        const ast::GenericConstraint* clause = nullptr;
        const ImportedGenericConstraint* imported = nullptr;
        std::unordered_map<std::string_view, TypeRef*> subst;
    };
    // fix #8649: EVERY inherited set of `self`'s type parameter at position
    // `gi` (empty when `self` writes its own clause for it, or inherits
    // nothing). The ONE lookup both consumers read: the body's view
    // (`forEachInheritedConstraintBound`, the bounds common to every set) and
    // the instantiation-site check (ExprTypecheck_Calls.cpp's
    // `checkMethodGenericConstraints`, every set). Defined in
    // ExprTypecheck.cpp beside `forEachInheritedConstraintBound`.
    // `md` is `self`'s own (local) declaration, which both callers already
    // hold — `self` is always a method whose body or call this module
    // type-checks.
    std::vector<InheritedConstraintSet> inheritedConstraintSets(
        const MethodSymbol* self, const ast::MethodDecl* md, std::size_t gi);
    // fix #8649: `ctr` read under `set.subst`.
    TypeRef* inheritedBound(const InheritedConstraintSet& set, TypeRef* ctr);
    // fix #8680 (§14.5 phase 3 / §14.2, v0.361): ONE item of a generic
    // method's own `where` clause — a KIND constraint (`class`, `value`,
    // `notnull`, `hashable`, `sendable`, `new()`, …) or a TYPE bound, the
    // bound PRE-RESOLVED (or none) rather than an unresolved ast::Type, so
    // the §14.2 check walks the LOCAL and the IMPORTED source with the SAME
    // body (fix #4624's both-sources normalization).
    struct MethodConstraintItem {
        std::string_view kind;
        TypeRef* bound = nullptr;         // "type" kind only
        std::string_view boundParamName;  // set when `bound` is
            // itself an unresolved bare single-identifier (a
            // sibling type parameter of this same method) —
            // empty otherwise.
    };
    struct MethodGenericConstraint {
        std::string_view typeParam;
        std::vector<MethodConstraintItem> items;
    };
    // fix #4624 (§14.2, v0.307): the both-sources view of `ms`'s own `where`
    // clauses. A ROUTINE of its own since #8680, so the §14.5 phase-3
    // completion path can build the SAME view of the SAME method.
    std::vector<MethodGenericConstraint> collectMethodGenericConstraints(
        MethodSymbol* ms, const ast::MethodDecl* md);
    // fix #8680 (§14.5 phase 3 / §14.2, v0.361): the §14.2 constraint check
    // at a generic method's CALL SITE. It was a lambda inside `typeCall`,
    // which the §14.5 phase-3 completion path could not reach: the TARGET
    // binds a type parameter AFTER `typeCall` has run, so a parameter bound
    // only from the target was never checked against its `where` clause.
    // `onlyParams` restricts the check to the named parameters (the phase-3
    // path asks for the TARGET-BOUND ones only — the argument-bound ones
    // were checked at the call site, and re-checking them would report
    // their diagnostic twice); null checks them all.
    void checkGenericMethodConstraints(
        const ast::CallExpr& ce,
        const std::vector<MethodGenericConstraint>& methodGenericConstraints,
        const std::unordered_map<std::string_view, TypeRef*>& subst,
        bool inferred,
        const std::unordered_map<std::string_view, bool>& narrowedOnlyBinding,
        const std::unordered_set<std::string_view>* onlyParams);
    // fix #8680 (§14.5 phase 3 / §14.2, v0.361): the §14.5 phase-3 path's
    // own entry point — the §14.2 check on the FULL substitution, after the
    // TARGET bound a type parameter.
    void checkTargetBoundGenericConstraints(
        const ast::CallExpr& ce,
        const std::unordered_map<std::string_view, TypeRef*>& targetSubst,
        const std::unordered_map<std::string_view, TypeRef*>& argSubst,
        const std::unordered_map<std::string_view, bool>& narrowedOnlyBinding);
    // fix #8618 (spec §14.2, v0.357): a TypeRef for a type parameter that no
    // AST site in this scope spells — the inherited clause names the BASE's
    // method type parameter, and the current method's own parameter is
    // renamed onto it. The synthetic node carries the NAME (the one thing a
    // bare-parameter TypeRef is identified by — `TypeRef::headName`) and the
    // `Param` binding record, exactly as the resolver's own type-parameter
    // TypeRef does. Defined in ExprTypecheck.cpp beside
    // `forEachConstraintBound`.
    TypeRef* typeParamTypeRef(std::string_view name);
    // fix #7086 (§14.2, v0.340) + stdlib §4.1, §4.2, §4.12, §4.13: the
    // constraint-derived BUILTIN COLLECTION view of the bare type parameter
    // `paramName` — the declaration-less TypeRef of the builtin collection
    // interface head the parameter is constrained to (`IList<int>` for
    // `where T: IList<int>`), when that head's DOCUMENTED surface declares
    // `member`. Null when there is no such bound, or when the bound's head
    // does not declare that name.
    //
    // The eight builtin collection heads carry NO declaration, so the
    // ordinary constraint walk cannot see them and §14.2's "inside the
    // generic body, T's surface includes IFoo's members" reaches them
    // nowhere. This asks the same question over the DECLARATION-LESS bounds
    // and over a USER interface's declaration-less ancestors (stdlib §4.1's
    // `interface MyI: IList<int>`), and answers it with the stdlib's own
    // documented surface.
    TypeRef* constraintCollectionView(std::string_view paramName,
                                      std::string_view member);

    // fix #7086 (§14.2, §22.3, §22.5, §5.1, v0.340; stdlib §4.1, §4.2,
    // §4.12, §4.13): type a call to a documented builtin-collection member
    // reached through a type parameter's constraint AGAINST THE MEMBER'S
    // REAL SIGNATURE — its arity, its argument types, and (on the owning
    // heads) its `owned` parameter slot — or REFUSE it loudly.
    //
    // `view` is the constraint-derived head (the declaration-less TypeRef of
    // `IList<int>` for `where T: IList<int>`), and `member` the name the
    // head declares. Returns true when the call is admitted; false when a
    // diagnostic has been reported (the caller then reports nothing more).
    bool builtinCollectionConstraintCallChecked(const ast::CallExpr& ce,
                                                TypeRef* view,
                                                std::string_view member);

    // Slice S6: in-progress method static-ness, so visitExpr's
    // IdentifierExpr handling can diagnose `this`/`base` in static
    // member bodies.
    bool inStaticMember_ = false;
    // fix #8089 (§9.4): the instance PropertyDecl whose accessor body is being
    // visited, else null.
    const ast::PropertyDecl* currentAccessorProp_ = nullptr;
    // fix #XXXX (§22.5, v0.334): true while visiting a default-value
    // expression. `lookupName` checks this to reject instance state
    // (instance fields, instance properties) in defaults — a default
    // belongs to the method's signature, not to a receiver's frame.
    bool inDefaultValueExpr_ = false;
    // fix #XXXX (§22.5, v0.334): set by `lookupName` when an instance member
    // is resolved inside a default-value expression. Checked and reported in
    // `visitMethodParams` after `visitExpr` returns.
    std::string defaultValueInstanceStateRef_;
    // fix #9488 (§22.5, v0.360): the `this.`-qualified arm of the §22.5
    // default-value gate. `lookupName` writes `defaultValueInstanceStateRef_`
    // for the BARE-NAME spelling of an instance member; the `this.`-qualified
    // spelling resolves through the member-access path and never reaches that
    // arm, so a default like `M(a: int := this.X)` was ADMITTED and its value
    // SILENTLY VANISHED. This writes the SAME channel, so the two spellings
    // answer with the ONE §22.5 diagnostic, at the default expression's own
    // position.
    void checkDefaultValueThisRef(const ast::IdentifierExpr& id);
    // §5 / issue #184: when a LocalDecl has an explicit wider integer type
    // (long, ulong, uint) and the initializer is an unsuffixed int literal
    // that overflows int, widen it to the declared type instead of erroring.
    PrimitiveType currentLiteralWideningHint_ = PrimitiveType::None;
    // fix #10940 (§4.2 *Target-typed integer constants*, §5.1 *Constant
    // narrowing*, §15.4 *Collection literals*, §16.1 *The element type of a
    // range literal*, v0.376): the WRITTEN TARGET TYPE of the literal being
    // visited, when the position supplies one.
    //
    // §4.2: an unsuffixed integer literal whose value exceeds `int`'s range
    // "has no standalone type: it is an integer compile-time constant (§17.14)
    // admitted exactly where §5.1's constant narrowing admits one — at a
    // declared integer target whose range contains it, taking that target's
    // type, including every written-declared-type position (§17.7) whose
    // written type is an integer type (`var x: long := 3_000_000_000;`) and
    // the two component-typed sites beside the family that §5.1 names, a
    // collection-literal element and an enum constant value (§10.2)". §5.1's
    // own sentence names the same two component-typed sites ("collection-
    // literal elements (§15.4), and default arguments — the list is
    // illustrative, not closed: it covers every written-declared-type
    // position (§17.7) and the two component-typed sites beside that family
    // (a collection-literal element, an enum constant value)").
    //
    // So an element's DECLARED type is a target for the §4.2 widening, and
    // so is a range literal's `T` (§16.1: "a range literal … takes its `T`
    // from its position where the position supplies an integer type or
    // `char`: a declared `Range<T>` location (`var r: Range<long> := 0..10;`,
    // a `Range<T>` field, parameter or return, an argument at a `Range<T>`
    // parameter) … The literal is read as a `Range<T>` when every written
    // endpoint converts to `T` under §5.1 — a constant by its value, any
    // other endpoint by the conversion table — and each endpoint is then a
    // `T`").
    //
    // This member carries that target from the position that KNOWS it (the
    // typed local, the typed local const, the typed field, the typed
    // property, the assignment, the return, the call argument, the default
    // parameter value) into the literal's OWN visit, where the widening is
    // decided — through `currentLiteralWideningHint_`, the SAME mechanism a
    // typed declaration uses (#184), so there is ONE §4.2 widening rule and
    // not a second one.
    //
    // NULL means "no written target here" — the position does not supply
    // one, so the literal keeps today's typing (an over-`int` literal is the
    // §4.2 error).
    const TypeRef* currentLiteralTargetType_ = nullptr;
    // fix #10940 round 2 (§22.6 *Overload resolution*, §4.2 *Target-typed
    // integer constants*, §5.1 *Constant narrowing*, §15.4, §16.1, v0.376):
    // true while a COMPONENT-TYPED argument's §4.2 widening must NOT happen.
    //
    // §22.6: "If no candidate is unambiguously better, the call is ambiguous
    // and is a compile error. The compiler reports the error and cites the
    // candidate overloads; it never silently selects one." So a call whose
    // candidates' ELEMENT types can hold an over-`int` constant (more than
    // one of them) is AMBIGUOUS, and the constant must not be widened into
    // one candidate's element type — the widening picks a candidate, and
    // §22.6 forbids that pick. With the widening suppressed the constant
    // keeps today's typing and the call is REFUSED (the literal's own §4.2
    // error), which is the shape the call had before the widening reached
    // the component-typed sites.
    bool currentLiteralNoElementWiden_ = false;
    // §4.2 / issue #1155: true while typing an integer literal that is the
    // direct operand of a unary minus. A signed type's negative boundary
    // magnitude (|long.MinValue| = 2^63) is one greater than its positive
    // maximum, so `-9223372036854775808L` is long.MinValue and must be
    // admitted even though the bare literal `9223372036854775808L` overflows
    // `long`. Set by visitExpr around the operand of a unary `-`.
    bool literalUnderUnaryMinus_ = false;
    // Slice S7: tracks whether we're inside a constructor (or static
    // constructor) body — the only places where `this.<readonly>` may
    // be assigned. Field initializers are handled separately (slice
    // S7 doesn't flag those — they're part of the initialization flow).
    bool inConstructor_ = false;
    // Slice S21: the return-form context of the callable currently
    // being walked, for the §21.7 form rules.
    enum class ReturnCtx { None, ValueMethod, VoidMethod, CtorDtor };
    ReturnCtx returnCtx_ = ReturnCtx::None;
    // Slice T3: the resolved return type of the value-returning
    // callable currently being walked (null otherwise), for primitive
    // return-value assignability (§5.1).
    TypeRef* currentReturnType_ = nullptr;
    // Slice S26: enclosing-loop nesting depth, for the §21.5 rule that
    // `break`/`continue` are legal only inside a loop.
    int loopDepth_ = 0;
    // §21.5 (v0.201, #2051): the loop label of each enclosing loop, outermost
    // first — one entry per open loop (empty for an unlabeled loop). Its size is
    // kept equal to `loopDepth_`. Used to reject duplicate labels ("labels do
    // not shadow"), to resolve a labeled `break`/`continue` target (and compute
    // its nesting offset for codegen), and to apply the `finally`-boundary rule
    // to the resolved target. Reset across the callable (lambda) boundary
    // alongside `loopDepth_`, so a label is visible only within its own callable.
    std::vector<std::string_view> loopLabelStack_;
    // §7.4 (#2152): per-loop collector of the flow-narrowing state snapshotted
    // at each `break`/`continue` edge. Both edge kinds can reach the after-loop
    // program point — `break` exits the loop directly; `continue` jumps to the
    // condition re-check, which on cond-false also exits — so each edge's state
    // is a possible after-loop state and must be folded into the join. #2118's
    // entry ∩ fall-through-exit model missed these edges, so a local an edge
    // left possibly-null was wrongly narrowed non-null after the loop
    // (over-narrowing → a bare member access accepted that §7.4 rejects). One
    // collector per active loop, parallel to `loopLabelStack_` (back =
    // innermost); a labeled `break L`/`continue L` routes its snapshot to the
    // TARGET loop's collector via `targetLoopOffset`. Saved/cleared/restored
    // across the lambda boundary alongside `loopLabelStack_` (a lambda is its
    // own callable — a `break` inside it cannot target an enclosing loop).
    struct LoopEdgeNarrowing {
        std::vector<std::unordered_set<Symbol*>> nullEdges;
        std::vector<std::unordered_set<Symbol*>> initEdges;
        std::vector<std::unordered_map<Symbol*, TypeRef*>> typeEdges;
        std::vector<std::set<std::pair<std::uint32_t, std::uint32_t>>>
            fieldEdges;
        // #6114: true for a `continue` edge (a BACK-edge: it reaches the loop
        // head again), false for a `break`. Parallel to the vectors above.
        std::vector<bool> isContinue;
    };
    std::vector<LoopEdgeNarrowing> loopEdgeNarrowing_;

    // fix #6114 (§7.4 "Narrowing is flow-sensitive: at each program point the
    // compiler tracks, per local variable … whether its value is known
    // non-null"; "How narrowing is invalidated"; §12.7 "Reassignment within
    // the controlled block invalidates the type narrowing", v0.338): a point
    // inside a loop is reached from the loop's entry AND from its back-edges,
    // so a fact carried in from before the loop holds there only if the loop
    // body does not invalidate it before control comes round again.
    //
    // The body is walked once, with the entry facts in force. A frame per
    // open loop records, for each local, the first place that RELIED on a
    // fact carried in from before that loop (`…Uses`); when the walk reaches
    // the loop's end, a relied-on fact that is missing at any back-edge (the
    // body's end, each `continue`) is reported at the place that relied on
    // it. A loop that never relies on the fact, or never loses it, is
    // unaffected — in particular a body that reassigns the local to a
    // non-nullable value (`best := it`), or re-tests it, keeps compiling.
    //
    // "Carried in" versus "established on this iteration" is tracked in the
    // flow state itself, so every existing save / restore / all-paths join
    // carries it for free: establishing a fact inside a loop also inserts a
    // private MARKER symbol (one per frame, local and fact kind; never
    // returned by any lookup) into `nullNarrowed_`. Fact present + marker
    // present = established on this iteration on every path here; fact
    // present + marker absent = (at least on one path) carried in. An
    // intersection join yields exactly that reading.
    struct LoopFactUse {
        SourceLocation loc;
        TypeRef* type = nullptr;   // the narrowed type relied on (type uses)
    };
    struct LoopFactFrame {
        std::unordered_map<Symbol*, Symbol*> nullMarkers;
        std::unordered_map<Symbol*, Symbol*> typeMarkers;
        // First reliance on a carried-in non-null fact that the null-test set
        // alone must supply / that either set may supply (§7.4 vs the
        // declaration-initializer knowledge, see `initNarrowed_`).
        std::unordered_map<Symbol*, LoopFactUse> nullSetUses;
        std::unordered_map<Symbol*, LoopFactUse> anySetUses;
        std::unordered_map<Symbol*, LoopFactUse> typeUses;
        // fix #6835 (§7.4, v0.340): the same bookkeeping for a `readonly`-
        // field fact, keyed by its (rootId, fieldId) narrowing key. The marker
        // is a reserved key `(markerId, 0)` inserted into `fieldNarrowed_`
        // itself, so it rides exactly the joins, drops and `try` filters the
        // field fact rides. Ordered maps: iteration order reaches diagnostics.
        using FieldKey = std::pair<std::uint32_t, std::uint32_t>;
        std::map<FieldKey, FieldKey> fieldMarkers;
        std::map<FieldKey, LoopFactUse> fieldUses;
    };
    std::vector<LoopFactFrame> loopFactFrames_;
    std::vector<std::unique_ptr<LocalSymbol>> loopFactMarkers_;
    // The expression / statement being visited: where a reliance is reported.
    SourceLocation factUseLoc_;
    // The operand of the `is` / `is not` test being visited (not a reliance).
    const ast::Expr* typeTestOperandNode_ = nullptr;
    // Does control never reach the end of this loop body? Counts `break` /
    // `continue` (which `bodyAlwaysExits`, a §21.7 return-on-every-path
    // predicate, does not).
    bool loopBodyEndUnreachable(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // A fact for `sym` was just established at this point (null test,
    // non-nullable assignment or initializer, type test): mark it as
    // established-on-this-iteration in every open loop.
    void confirmNullFact(Symbol* sym);
    void confirmTypeFact(Symbol* sym);
    // The checker just relied on `sym`'s fact. `nullSetOnly`: only the
    // null-test set could have supplied it.
    void noteNullFactUse(Symbol* sym, bool nullSetOnly);
    void noteTypeFactUse(Symbol* sym, TypeRef* narrowed);
    // fix #6835: the readonly-field counterparts. `fieldFactHolds` is the one
    // read of `fieldNarrowed_` for a use: it answers membership and records
    // the reliance. Marker ids count down from UINT32_MAX, above every dense
    // narrowing id, so `dropFieldFactsRooted`'s per-root range never meets one.
    void confirmFieldFact(const std::pair<std::uint32_t, std::uint32_t>& key);
    bool fieldFactHolds(const std::pair<std::uint32_t, std::uint32_t>& key);
    std::uint32_t nextFieldFactMarkerId_ = UINT32_MAX;
    void pushLoopFactFrame();
    // Report every relied-on carried-in fact missing at a back-edge of the
    // innermost loop, then close its frame. `bodyEndIsBackEdge` is false when
    // the body always leaves before its end.
    void popLoopFactFrame(bool bodyEndIsBackEdge,
                          const LoopEdgeNarrowing& edges);
    // Slice S27: enclosing catch-arm-body depth, for the §31.5 rule
    // that a bare `throw;` / `throw` re-raise is valid only in a catch
    // arm body.
    int catchDepth_ = 0;
    // per §31.2: `return` inside a `finally` block is a compile error.
    // Appendix A grammar: "`return` does not appear in `finally` blocks."
    // Tracks finally-block nesting so visitStmt can reject ReturnStmt there.
    // per §21.7 (#1589): also reset (to 0) across a lambda boundary — a
    // lambda is its own callable, so a `return` inside it exits the lambda,
    // not the enclosing method, and is unaffected by that method's `finally`
    // (mirrors the `loopDepth_`/`catchDepth_`/`finallyLoopBoundary_` reset).
    int finallyDepth_ = 0;
    // per §21.5/§31.2 (v0.182, #1578): `loopDepth_` measured at the point
    // the nearest enclosing `finally` body was entered. A `break`/`continue`
    // whose target loop (the loop active at `loopDepth_` when the jump is
    // visited) was already open at that boundary was opened *outside* the
    // `finally` and therefore encloses it — such a jump would silently
    // discard an in-flight exception when the `finally` runs during
    // exception propagation. A target loop opened strictly after the
    // boundary is wholly inside the `finally` and is unaffected. -1 means
    // "not currently inside a finally"; also reset across a lambda boundary
    // (a lambda is its own callable, unaffected by an enclosing method's
    // `finally` — mirrors the `loopDepth_`/`catchDepth_` reset there).
    int finallyLoopBoundary_ = -1;
    // Slice S29: true while walking a field/auto-property initializer,
    // for the §22.8 rule that initializers may not observe instance
    // state (`this`, `base`, instance members).
    bool inFieldInitializer_ = false;
    // §22.10: true while the arguments of a class's inheritance clause are
    // typed. A name of the class's own parameter list reads the parameter there,
    // which §7.4 narrows; its symbol is the positional field.
    bool inInheritanceClause_ = false;
    bool isInheritanceClauseParameter(const FieldSymbol* fs) const {
        return inInheritanceClause_ && fs && fs->posParam &&
               fs->parent == currentType_;
    }
    // fix #3227 (§22.10 / §22.5 / §22.8 step 0, v0.254): true while walking a
    // primary-ctor parameter's `:= Expr` default. The default may read earlier
    // primary-ctor parameters (§22.5 "Permitted default-value expressions"),
    // and those references resolve against the SAME object instance — the
    // captured parameter is consumed BY the default's evaluation, not consumed
    // and routed onward as an init field's value (the §22.8 case `inFieldInitializer_`
    // covers). The §22.10 capture-iff-used rule below routes the reference
    // to `posParamBodyRef` (capture the parameter as a field) rather than
    // `posParamInitRef` (consume into an init field), so an earlier parameter
    // referenced ONLY inside a later default still becomes a real captured
    // field slot. Distinct from `inFieldInitializer_` so the §22.8 instance-
    // member gate (this/base/instance field) still fires inside defaults.
    bool inPrimaryCtorDefault_ = false;
    // §10.6 (#772): true while typechecking the arm guards/bodies of a `case`
    // whose scrutinee is an enum (the scope into which that enum's constants are
    // injected). Gates the bare-enum-constant exprType attachment so it applies
    // only there — never in an enum-constant initializer's sibling arithmetic.
    bool inEnumScrutineeCaseArms_ = false;
    // async-readiness 3b (§30.2 / Appendix C.6): true while walking the body
    // of an `async` method or `async` lambda — the contexts where `await` is
    // valid. Reset to false across every lambda boundary (a non-async lambda
    // nested in an async method is itself a synchronous context) and set from
    // the lambda's `isAsync` flag. Static field initializers and static
    // constructors are never async, so an `await` there is rejected by this
    // gate without special-casing (Appendix C.6).
    bool inAsyncContext_ = false;
    // §17.15 / §30.5 (v0.216, #2098): true while visiting the clauses/body of
    // a binding atom `(var x := E; body)`. Consulted by the `await` typing arm
    // to reject `await` INSIDE a binding atom in an async body — the async
    // lowering's hand-rolled state machine performs a statement-level
    // frame-local scan, so an atom binding would stay alloca-backed across
    // the suspension (a silent miscompile); until the scan learns BindExpr
    // (#2122) the conservative targeted rejection stands. Reset to false
    // across a lambda boundary (a nested lambda's body is its own function —
    // an await there suspends the lambda's state machine, not the atom's
    // enclosing frame).
    bool inBindAtom_ = false;
    // narrow #4059 (§9.5, v0.295): set (saved/restored) around the visit of
    // a `WithExpr`'s `source` so `checkNewExprArgs`'s §9.1/§9.2 body-only-record
    // rejection (#4059) does not fire when `new T() with(F := v)` is parsed —
    // the `with(...)` clause IS the construction form (§9.5), so the implicit-
    // default premise ("no declared ctor → error") is moot when the with-clause
    // supplies every field. Reset to false across a lambda boundary by virtue
    // of being a per-visit bool on the visitor itself, mirroring `inBindAtom_`'s
    // pattern.
    bool inWithExprSource_ = false;
    // §28.3 A7 (v0.209, #2080): the ONE expression node currently admitted to
    // be a MarkedTransferExpr — set (saved/restored) around the visit of each
    // admitted child: an if-expression branch (ConditionalExpr then/else) or
    // an expression-`case`/`when` arm result (CaseArm exprBody). The
    // MarkedTransferExpr arm checks `&e == markedArmSlot_`, so a marker
    // NESTED inside an admitted child (`(if c then f(owned x) else y)`) is
    // still rejected — admission is the exact arm position, not the subtree.
    const ast::Expr* markedArmSlot_ = nullptr;
    // §7.4, §20: the branches and arms that read a binding which their own
    // condition has narrowed non-null. The narrowing ends with the branch, so
    // the common type asks here.
    std::unordered_set<const ast::Expr*> narrowedBranchReads_;
    // Visits the value of an `if` expression's branch or a `case` arm.
    void visitBranchValue(const ast::Expr& e);
    // §35.5 (v0.209/#2080 F4): the case-SCRUTINEE node currently being
    // visited (CaseExpr/CaseStmt). A MarkedTransferExpr here is the separate
    // owning-match scrutinee production — routed to the §35.5 targeted
    // rejection (#2124), not the A7 positional reject.
    const ast::Expr* caseScrutineeSlot_ = nullptr;
    // fix #7926 (§28.8.1 / Appendix A.7 MoveExpr, v0.350): the LOCAL
    // DECLARATION INITIALIZER node currently being visited. Set
    // (saved/restored) around the initializer's visit, exactly like
    // `markedArmSlot_` / `caseScrutineeSlot_` above. The `move` operand
    // checks in ExprTypecheck_Exprs.cpp read it to know that the `move`
    // expression being typed is a BINDING POSITION (the whole RHS of a
    // `var` / `using var` declaration) — the position §28.3's consume table
    // and A.7's "the entire RHS of a binding" name, and the one the
    // fresh-producer marker rule (§22.3 / K3.13) is decided at. The other
    // positions have their own authority (§22.3's call-site marker economy
    // at an owned argument, §28.3's marker-free positions at a return /
    // throw / discard / owned-slot store), so the operand rule is not
    // extended to them here.
    const ast::Expr* localDeclInitSlot_ = nullptr;
    // fix #8626 (§14.5 phase 3, v0.357): the CALL that is, as a whole, the
    // operand of a §14.5 phase-3 target context this checker completes
    // inference at — the initializer of a typed local, or a `return` operand
    // under a declared return type (the two sites that call
    // `inferReturnTargetTypeArgs`). Saved/restored around that operand's
    // visit. `typeCall` consults it to tell a call whose type parameter a
    // bare-`null` lambda body left unbound — which a target may still
    // complete — from one with no target, which is the phase-3 error at once.
    const ast::CallExpr* phase3TargetCall_ = nullptr;
    // fix #8626: a call `typeCall` left with a type parameter unbound
    // because the only position that would have bound it is a lambda whose
    // body is a bare `null`, and that sits in a phase-3 target context. The
    // target site resolves (and erases) it via
    // `completeBareNullLambdaFromTarget` right after the operand's visit.
    struct BareNullTargetPending {
        std::string methodName;
        std::vector<std::string_view> unbound;  // declaration order
        std::unordered_map<std::string_view, TypeRef*> argSubst;
        // The RETURN slot of each function-typed formal whose argument is a
        // bare-`null` lambda (raw, pre-substitution).
        std::vector<TypeRef*> nullBodyReturnSlots;
    };
    std::unordered_map<const ast::CallExpr*, BareNullTargetPending>
        bareNullTargetPending_;
    // fix #8680 (§14.5 phase 3 / §14.2, v0.361): the ARGUMENT-derived
    // substitution of a generic method's call, recorded where the §14.2
    // check ran on it. The §14.5 phase-3 completion path binds a type
    // parameter AFTER the call was typed, so it needs the argument-derived
    // bindings to judge the FULL substitution (§14.5: "§14.2 constraint
    // satisfaction is checked after inference completes, on the full
    // substitution") — a `where T: U` bound names a SIBLING parameter, and
    // the sibling's binding is the argument's.
    struct GenericCallInference {
        std::unordered_map<std::string_view, TypeRef*> argSubst;
        // fix #10449 (§22.6 / §14.2 case 2, v0.361): the parameters whose
        // binding came ONLY from a §7.4-NARROWED argument — a narrowed read
        // binds a NON-NULLABLE type argument (§22.6), so the §14.2 bound
        // check must not read the substitution's carried nullability as a
        // violation.
        std::unordered_map<std::string_view, bool> narrowedOnly;
    };
    std::unordered_map<const ast::CallExpr*, GenericCallInference>
        genericCallInference_;
    // #721/§29.5: true while visiting an iterator method body (sync or async,
    // i.e. it contains `yield`). A plain `return;` in an iterator is forbidden
    // (use `yield break`); for an ASYNC iterator §21.7 does not catch it (it is
    // a VoidMethod ctx), so checkReturnForm consults this flag.
    bool inIteratorMethod_ = false;
    // §29.9: true while visiting a lambda body. `yield` is a method-level
    // construct only, so a `yield`/`yield break` inside a lambda is rejected
    // (otherwise codegen builds a malformed iterator state machine for the
    // lambda and the program SIGSEGVs at runtime — #747 R42). Saved/restored
    // (not just set) so nested lambdas behave correctly.
    bool inLambda_ = false;
    // fix #6721 (§9.4 / §22.7, v0.340): the outermost lambda being visited
    // inside a record constructor body (instance), or null. An identifier in
    // its body that names the receiver marks it on the SemaContext.
    const ast::LambdaExpr* ctorLambdaRoot_ = nullptr;

    // §22.16 (v0.240, #2942): true while visiting a contract clause's
    // expression (`requires` / `ensures`). Used by the IdentifierExpr
    // resolution path to give a context-aware diagnostic when the contextual
    // keywords `result` / `old` appear inside a clause (or outside one):
    // inside `ensures`, they are rejected as not-yet-implemented per #2942;
    // outside any clause (or inside a `requires`/`invariant` clause, where
    // §22.16 also forbids them), they are reported as contextual keywords
    // reserved for `ensures` rather than the generic "unresolved identifier"
    // — the loud-reject path the issue asks for. Reset to false across every
    // lambda boundary (a nested lambda body is its own callable, not a
    // clause context) and set from `runMethodBody`'s clause loop.
    bool inContractClause_ = false;
    // §22.16 (v0.240, #2942): the kind of the clause currently being visited,
    // or `None` when not inside a clause. Read by the IdentifierExpr handler
    // to choose between the inside-`ensures` (not-yet-implemented) and
    // outside-`ensures` (contextual-keyword) diagnostics. Mirror of the
    // AST's `ast::ContractClause::Kind`, kept as a plain enum here so the
    // sema layer does not pull in the AST header for a 3-valued flag.
    enum class ContractClauseKind { None, Requires, Ensures };
    ContractClauseKind currentClauseKind_ = ContractClauseKind::None;
    // §22.16: a `static` clause qualifier demands the proven tier. The
    // clause loop in ExprTypecheck.cpp's runMethodBody sets the kind and
    // `inContractClause_` flags before calling visitExpr(*c.expr); this
    // third flag carries the `static` bit (the AST node has it; the
    // sema layer keeps a mirrored bool to avoid an AST header include).
    // Set / restored inside visitExpr via a clause-entry guard that
    // matches the clause expression by pointer (the only AST node whose
    // pointer matches `currentMethodDecl_->clauses[i].expr.get()` is the
    // top-level clause visit — sub-expression visits never match, so
    // the flag stays set throughout the recursive walk and restores
    // cleanly on return).
    bool currentClauseIsStatic_ = false;

    // per §24: when about to visit an event-handler lambda argument
    // (`<event>.Subscribe(h)` / `.Add` / `.Remove`, or `event += h`), this
    // holds the event's payload type so the lambda's untyped parameter is
    // given the handler's parameter type `T` — letting the body resolve
    // `e.Field` etc. Null when not in an event-handler context. Consumed (and
    // cleared) by visitExpr(LambdaExpr).
    TypeRef* pendingLambdaParamType_ = nullptr;

    // §23 (#1192): the member-access node that is the DIRECT target of a plain
    // `:=` assignment (e.g. `c.X` in `c.X := 7`). Set around the assignment
    // target's visitExpr in the AssignmentStmt handler; consumed by
    // resolveMemberAccess to EXEMPT exactly that node from the write-only
    // (set-only) property read diagnostic — a plain `:=` to a set-only property
    // is a write (handled by the setter), but any other access position (a
    // read, a compound-assignment target, an intermediate `.x` in a chain, an
    // RHS) is a read and must be rejected.
    const ast::Expr* plainSetAssignTargetNode_ = nullptr;

    // fix #9811 (§27.6, v0.360: "setter references are not supported"): the
    // DIRECT target of an assignment of ANY operator (`:=` and every compound
    // `op=`) or of an IncrementStmt (`++`/`--`). Unlike
    // `plainSetAssignTargetNode_` it is set for a compound target too. A
    // type-qualified instance property spelled in a write position is not a
    // §27.6 formation, so resolveMemberAccess does not form its getter there
    // (with `refOutArgTargetNode_`, the `ref`/`out` argument operand).
    const ast::Expr* writeTargetNode_ = nullptr;
    bool isWriteTargetNode(const ast::Expr* e) const {
        return e != nullptr &&
               (e == writeTargetNode_ || e == refOutArgTargetNode_);
    }

    // fix #2543 (§23, v0.236): mirror of `plainSetAssignTargetNode_` for
    // `ref`/`out` call/constructor argument operands. The bare-read-of-
    // write-only-indexer gate (ExprTypecheck_Exprs.cpp user-defined-indexer
    // visit) must NOT fire when the IndexExpr is the operand of a `ref`/`out`
    // argument: that operand position has its OWN specialized check in
    // `checkRefOutPropertyOperand` (#2530), which correctly rejects `ref`
    // and admits `out`. Without this exemption, an `out d[i]` against a
    // write-only indexer would be incorrectly rejected here BEFORE the
    // (correct) ref/out operand pass even runs. Saved/restored around each
    // CallArgument/NewExpr-arg visit. A `nullptr` (default) means the
    // current IndexExpr is NOT a ref/out operand and the gate fires
    // normally for write-only indexers.
    const ast::Expr* refOutArgTargetNode_ = nullptr;

    // fix #4806 (§12.7 / §22.3, v0.307): the bare `ref`/`out` operands whose
    // §12.7 narrowing the IdentifierExpr visit deliberately did NOT apply
    // (they name the DECLARED location). Read only by the two §22.3
    // exact-referent diagnostics, which append a copy-out hint when the
    // mismatching operand is in this map: the user almost certainly meant
    // the narrowed type, and the sound way to pass it is a fresh local.
    //
    // narrow #4806 (§12.7 / §22.3, v0.307): maps to the NARROWED TypeRef
    // captured at the moment the narrowing was suppressed (rather than a bare
    // presence set), because the call-argument visit that runs right after
    // this one unconditionally erases `narrowings_[sym]` for every ref/out
    // operand (§7.4 invalidation, ExprTypecheck_Exprs.cpp ~9192) — by the
    // time checkArgsAgainstParams builds the diagnostic, `narrowings_` no
    // longer has the entry. Capturing the type here, before that erasure, is
    // what lets the hint verify the copy-out it suggests actually type-checks
    // (narrow #4806's Note A).
    std::unordered_map<const ast::Expr*, TypeRef*> refOutSuppressedNarrowing_;

    // fix #829 / §A.7: when a lambda's expected type is a known function type
    // `(T1, …, Tn) -> R` (a typed-local initializer, an assignment RHS, or a
    // call argument bound to a function-typed parameter), this holds those
    // positional parameter types so an UNTYPED lambda parameter (`(a, b) => …`)
    // is given its inferred type. Without it the params stay untyped and the
    // body's operator/member resolution falls back to primitives — e.g. a
    // user-defined `operator +` on a record is missed and codegen emits a raw
    // `add` on the record struct (malformed IR). Consumed (and cleared) by
    // visitExpr(LambdaExpr); positionally matched to the lambda's params.
    std::vector<TypeRef*> pendingLambdaParamTypes_;

    // issue #777 / §30.6: when about to visit an `async` lambda whose expected
    // function type is `(…) -> Task<T>` / `(…) -> OwningTask<T>`, this holds the
    // peeled element type T so the lambda visitor can reject a forgotten `await`
    // (an expression body that produces a `Task` value where T is expected).
    // Null otherwise. Consumed (and cleared) by visitExpr(LambdaExpr).
    TypeRef* pendingLambdaReturnType_ = nullptr;

    // §27.3 (v0.226, #2107): when about to visit a lambda whose expected
    // function type is known from context (a typed local/field initializer
    // `var f: (…) -> R := …`, or a call argument to a `(…) -> R` parameter),
    // this holds the target's RETURN slot R so the block-body inference knows a
    // target exists and suppresses the divergent-return error — divergent
    // returns are checked against the target under §5.1 elsewhere, not unified
    // by inference. Distinct from pendingLambdaReturnType_ (which carries only
    // the peeled Task element T for the async forgotten-`await` check). Null
    // when no target return type is available. Consumed (and cleared) by
    // visitExpr(LambdaExpr) so a nested lambda never inherits it.
    TypeRef* pendingLambdaTargetReturn_ = nullptr;

    // fix #1820 (§28.3 / §28.8): the `funcReturnOwned` flag of the OUTER
    // function type (`(…) -> owned T`) whose return slot is in
    // pendingLambdaTargetReturn_. The flag does not live on the inner slot
    // itself, so the callee-side rule needs a separate thread-in. When true
    // the §28.8 transferring rule governs the slot and the §28.3 borrow
    // rule's check is suppressed. Cleared alongside pendingLambdaTargetReturn_.
    bool pendingLambdaTargetReturnOwned_ = false;
    // fix #6161 (§22.6 *Lambda-literal arguments*): true when the threaded
    // target return slot came from ONE member of an overload set (the call /
    // `new` site binds the first same-name / same-arity formal, not the
    // overload resolution's pick), so the slot must not classify the lambda.
    bool pendingLambdaTargetAmbiguous_ = false;

    // fix #10094 (§5.1, §14.2, §3.6 rule 2, §27.3, v0.361): true when the
    // threaded target return slot is a type WRITTEN in the ENCLOSING scope —
    // a typed local's / const local's / field's declared type, an assignment
    // target's type, or a formal BOUND by the call's EXPLICIT type argument
    // — and NOT a callee's own unsubstituted type parameter (an INFERENCE
    // slot, §14.5 phase 1: `App(lambda() => t)` binds `V` FROM the lambda's
    // own return type). A bare type parameter in a WRITTEN slot is a REAL
    // target, so §27.3's returned-value check must judge the lambda's body
    // against it (#10085 judged only the enclosing method's declared return
    // slot); in an inference slot it must not (#8808's exemption). Cleared
    // alongside pendingLambdaTargetReturn_.
    bool pendingLambdaTargetIsWritten_ = false;

    // fix #9539 (§28.3 *Bare-type-parameter returns* / *Calls mint* clause 7,
    // v0.360): the lambdas whose §28.3 producer-row callee-side rule was
    // ALREADY IN FORCE at the lambda visit (`checkConcreteSlotLambdaBody`
    // saw a CONCRETE class/interface target slot — e.g. a generic CLASS's
    // `classSubst` substitution, or an explicit method type-argument list
    // read at the call site). The call-site check that applies the CALLEE
    // METHOD's own type-argument substitution to a BARE type-parameter slot
    // (`checkBareTypeParamSlotLambdaArgs`) skips these, so one program gets
    // ONE diagnostic and not two.
    std::unordered_set<const ast::LambdaExpr*> producerRowCheckedLambdas_;

    // fix #3756 (§27.4 / §27.1, v0.286): true while visiting a lambda literal
    // that is a DIRECT call- or constructor-argument — a target-type context
    // genuinely exists there (the matched formal's declared function-type
    // slot), even when this argument-visiting pass cannot thread its exact
    // per-parameter type through `pendingLambdaParamType_(s)_` (e.g. a
    // callee whose OWN generic type parameter the slot is written in terms
    // of, resolved later by call-site monomorphization rather than by this
    // thread — fix #829/#505's exclusion; or a `new` constructor argument,
    // which has no `pendingLambdaParamTypes_` seeding path at all). Consulted
    // by visitExpr(LambdaExpr) so an unannotated parameter is rejected only
    // when NO target-type context exists at all (§27.4: "In top-level
    // contexts with no target type ... parameter types must be specified"),
    // never merely because this specific thread came up empty. Consumed
    // (and cleared) once per lambda so a nested lambda, or an argument
    // lexically after the lambda in the same call, does not inherit a stale
    // `true`.
    bool pendingLambdaArgContext_ = false;

    // issue #777 / §30.6: true when `t` is a Named `Task<…>` / `OwningTask<…>`
    // (the async task wrapper). Used to detect a forgotten `await`. STRICT
    // (non-nullable): use for §30.1 / §30.6's declared-wrapper checks where a
    // `Task?` is a different question.
    bool isTaskShapedRef(const TypeRef* t) const;

    // fix #4443 (v0.302, §17.13 / §28.3 Keying rule): the task-family
    // predicate with nullability STRIPPED. Used by §17.13's discard + anonymous-
    // binding halves and by §28.3's mint-announcing sites (calls-mint, function-
    // slot threading) where the rule keys on "is this a Task-family value".
    bool isTaskFamilyRef(const TypeRef* t) const;

    // fix #1820 (§28.3, v0.223 ruling; carried in v0.282): is `t` a concrete
    // class-or-interface slot that triggers the Concrete-slot function bodies
    // callee-side rule? Returns false for: null/Error type, an `owned`-marked
    // slot (transferred by §28.8), a `Task`-family slot (claimed by v0.190),
    // one of the eight iterator/enumerator interface heads (#1787),
    // a bare type parameter (claimed by v0.194), an inline-array/unit/primitive
    // slot, or a record/enum/choice/builtin value type.
    bool isConcreteSlotReturnType(const TypeRef* t) const;

    // §27.3 *Inferring `owned`*: one path of `lam` returns an owned value and
    // another a borrow, with no type to decide.
    void reportMixedLambdaReturns(const ast::LambdaExpr& lam);

    // fix #9127 / fix #9146 (§27.1.1 fourth bullet, §28.3.5 rows 1 and 4,
    // v0.359): the ONE definition of the "a plain function value may not be
    // passed where the target's return slot is `owned`" rule, shared by the
    // USER-declared parameter arm (`checkAssignable`) and the BUILT-IN
    // constructor/method arm (`checkBuiltinOwnedFnArg`).
    //
    // `src` is the function VALUE's type (the source of the conversion);
    // `targetReturnOwned` says whether the TARGET's return slot carries the
    // `owned` marker; `srcExpr` is the source EXPRESSION (a fresh lambda
    // literal is the callee-side-checked spelling — #9040/#1820: its body
    // must supply a fresh or owned value — and is skipped); `what` names the
    // position in the diagnostic.
    //
    // The rule: §27.1.1's fourth bullet ("Modifier slots (`owned`/`ref`/`out`/
    // `out owned`/`scoped`) must match exactly"). §28.3.5 row 4's
    // function-value-invocation cell reads the plain concrete class/interface
    // slot — a call through `() -> K` is a "Borrow … The result is never
    // owned"; row 1's is "Function-value invocation: Owned", so the CALLER
    // disposes each result. A value whose return slot is the plain `K`,
    // passed where the target declares `owned`, would hand the caller's
    // disposal obligation a borrow of storage someone else owns — a
    // heap-use-after-free.
    //
    // Returns true when the diagnostic was REPORTED (the caller stops).
    bool checkPlainFunctionValueAtOwnedSlot(const TypeRef* src,
                                             bool targetReturnOwned,
                                             const ast::Expr* srcExpr,
                                             const std::string& what,
                                             SourceLocation loc);

    // fix #9146 (stdlib §4.9, §4.14, §27.1.1 fourth bullet, §28.3.5 rows 1
    // and 4, v0.359): the BUILT-IN constructor/method argument check at a
    // parameter whose DECLARED type is a function type whose RETURN slot
    // carries the `owned` marker — `(…) -> owned K`.
    //
    // `head` is the built-in type head, `member` the member (EMPTY for a
    // CONSTRUCTOR); `args` the call's arguments; `instTy` the INSTANTIATION
    // the declared parameter type is read out of (the construction's target
    // type, or the receiver's type); `what` names the position.
    //
    // The declared RETURN slot is read out of the instantiation (the buffer's
    // element type, the dictionary's value type), and the `owned` marker
    // applies to the CLASS-typed presentation only (stdlib §4.14's two
    // presentations: the class-typed one declares `init: (int) -> owned T`,
    // the value-typed one declares `init: (int) -> T`).
    //
    // Returns true when the diagnostic was REPORTED (the caller stops).
    bool checkBuiltinOwnedFnArg(
        std::string_view head, std::string_view member,
        const std::vector<ast::CallArgument>& args, const TypeRef* instTy,
        const std::string& what);

    // fix #1820, #6710 (§36.5 row 4, §37.3, v0.376): does this return value of
    // `lam` hand out a fresh owned value — a producer
    // (`common::producesFreshOwnedValue`), its own `owned` parameter, or a local
    // of its own body that holds one at the return? The slot check rejects it at a plain class or
    // interface slot, and an inferred lambda whose every return path does it has
    // an `owned` return slot (#4027).
    bool lambdaReturnIsFreshOwned(const ast::LambdaExpr& lam,
                                  const ast::Expr& retVal) const;
    // #11323: is this value, which is no fresh one, KNOWN to lend its object:
    // a form that `common::sourceExprProducesItsObject` calls a lend, and
    // where it names a local, one whose record below says so (no
    // `kHoldsUndecided`, and a record at all: the binding of a pattern has
    // none)? `returnedFrom`: the value is returned from this lambda, where a
    // local of its own body that holds a fresh value is no lend either. A
    // return that is neither fresh nor a known lend leaves the inferred slot
    // of the lambda not decided (`TypeRef::inferredReturnNotDecided`).
    bool valueIsKnownLend(const ast::Expr& value,
                          const ast::LambdaExpr* returnedFrom) const;
    // The cell of the member body being checked
    // (`TypeRef::inferredReturnNotDecided`), made with its first inferred
    // lambda type. // per #11323
    std::shared_ptr<bool> inferredReturnCell_;

    // What the values written so far to each local are: freshly produced ones,
    // others, or both. A `null` has no value to own and counts as neither, and
    // so does an `await`, whose result this does not read.
    // `noteLocalWrite` records an initializer or assignment as it is visited;
    // a `return` of a local that held only fresh values there is recorded in the
    // context (`setLocalReturn`). // per §36.3 (v0.371), #8193
    static constexpr unsigned kHoldsFresh = 1;
    static constexpr unsigned kHoldsOther = 2;
    // A write that runs on every path fixed the local's state, and a later one
    // must match it. A mismatch leaves the local holding a fresh value on one
    // path and lending on another, so neither kind of return is right for it.
    static constexpr unsigned kStateFixed = 4;
    static constexpr unsigned kMismatch = 8;
    // Some value written to the local was neither fresh nor a known lend
    // (`valueIsKnownLend`). It stays set, and is no part of the state that the
    // three constants above describe. // per #11323
    static constexpr unsigned kHoldsUndecided = 16;
    std::unordered_map<const Symbol*, unsigned> localHolds_;
    void noteLocalWrite(const Symbol* local, const ast::Expr& value,
                        bool replaces);
    // The same record for a local that gets its value by another way than an
    // initializer or an assignment (§37.4): the recipient of an `out`
    // argument, the variable of a `for`. `kind` is `kHoldsFresh` or
    // `kHoldsOther`. // per #11323
    void noteLocalHolds(const Symbol* local, unsigned kind, bool replaces);
    // Each `out` argument of this call (`f(..)`, `f?(..)`, `new T(..)`) that
    // names a local: the local holds a fresh value after an `out owned` slot
    // (a declared formal, a built-in member's, `common::builtinOutOwnedArg`,
    // a function value's parameter), another one after a plain `out` slot,
    // and what it holds is not decided (`kHoldsUndecided`) where the slot
    // cannot be read. // per §22.4, §37.4, #11323
    void noteOutArgumentWrites(const ast::Expr& e);

    // "A lambda whose body — its expression body, or a `return` operand — is a
    // collection literal has no self-determined return type" (§14.5 phase 2,
    // v0.388): the literal takes its type from the return slot it is typed at.
    bool lambdaReturnsCollectionLiteral(const ast::LambdaExpr& lam) const {
        bool found = false;
        forEachLambdaReturnValue(lam, [&](const ast::Expr* value) {
            found = found ||
                    dynamic_cast<const ast::CollectionLiteralExpr*>(value);
        });
        return found;
    }

    // fix #1820 (§28.3): walk a lambda body and call `fn` for every value-
    // carrying return statement and the expression body (if present). The
    // walker descends through do/end, if/elif/else, while, for,
    // try/catch/finally, statement-position case block arms — matching
    // collectLambdaReturnTypes exactly so the rejection sees the same set
    // of return paths the inference sees.
    template <typename F>
    void forEachLambdaReturnValue(
        const ast::LambdaExpr& lam, F&& fn) const {
        if (lam.exprBody) fn(lam.exprBody.get());
        std::vector<const ast::Stmt*> stack;
        for (const auto& s : lam.stmts) stack.push_back(s.get());
        while (!stack.empty()) {
            const ast::Stmt* s = stack.back();
            stack.pop_back();
            if (!s) continue;
            if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
                if (rs->value) fn(rs->value.get());
                continue;
            }
            if (auto* bs = dynamic_cast<const ast::DoEndBlock*>(s)) {
                for (const auto& s2 : bs->body) stack.push_back(s2.get());
                continue;
            }
            if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s)) {
                for (const auto& s2 : ifs->ifBranch.body)
                    stack.push_back(s2.get());
                for (const auto& el : ifs->elifBranches)
                    for (const auto& s2 : el.body) stack.push_back(s2.get());
                for (const auto& s2 : ifs->elseBody) stack.push_back(s2.get());
                continue;
            }
            if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
                for (const auto& s2 : ws->body) stack.push_back(s2.get());
                continue;
            }
            if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
                for (const auto& s2 : fs->body) stack.push_back(s2.get());
                continue;
            }
            if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
                for (const auto& s2 : ts->body) stack.push_back(s2.get());
                for (const auto& arm : ts->catches)
                    stack.push_back(arm.body.get());
                for (const auto& s2 : ts->finallyBody) stack.push_back(s2.get());
                continue;
            }
            if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
                for (const auto& arm : cs->arms)
                    if (arm.bodyKind == ast::CaseArmBodyKind::Block)
                        for (const auto& s2 : arm.stmts)
                            stack.push_back(s2.get());
                continue;
            }
            // LocalDecl, AssignmentStmt, ExpressionStmt, BreakStmt,
            // ContinueStmt, ThrowStmt, YieldStmt, DiscardStmt — carry
            // expressions, not returns; nested lambdas inside those
            // expressions have their own callable and are excluded.
        }
    }

    // fix #1820 (§28.3): Concrete-slot function bodies callee-side check.
    // When a lambda is being type-checked at a function-type target whose
    // return slot is a concrete class/interface (per isConcreteSlotReturnType
    // above), reject every fresh-owned body return path. The caller is the
    // only parameter-thread-in point (`pendingLambdaTargetReturn_`).
    // `targetOwnedMarker` is the OUTER function type's `funcReturnOwned` flag
    // (the `(…) -> owned T` keyword) — when true, the §28.8 transferring
    // rule governs the slot and the §28.3 producer-row borrow rule does NOT
    // apply, so the callee-side check is suppressed entirely.
    void checkConcreteSlotLambdaBody(
        const ast::LambdaExpr& lam, const TypeRef* targetSlot,
        bool targetOwnedMarker,
        TypeRef* savedCurrentReturnType);

    // fix #6710: `var f := lambda(): W => new W();` (or `const`) has no
    // target, so the ascription is the slot `f` is called through: it "behaves
    // exactly as a method's declared return type". So it is for a lambda that is
    // called in place, in an arm, or returned by a lambda without a target. Every
    // other position may supply an `owned` target, which decides instead.
    // // per §27.3, §36.5 row 4
    void checkAscribedLambdaInitializer(const ast::Expr* init);

    // fix #9539 (§28.3 *Bare-type-parameter returns* / *Calls mint* clause 7,
    // v0.360): the §28.3 producer-row callee-side admission for a LAMBDA
    // ARGUMENT of a call to a GENERIC METHOD whose formal is a function type
    // whose RETURN slot is one of the METHOD's own bare type parameters.
    //
    // `subst` is the call's METHOD-level type-argument substitution (the
    // explicit `<…>` list, else the argument-inferred map) — the
    // instantiation the §28.3 *Bare-type-parameter returns* callee-side
    // admission is decided per (§3.6 rule 2). The check runs once the
    // substitution is known, i.e. AFTER the lambda body was typed, which is
    // why it lives at the call site and not in the lambda visitor.
    void checkBareTypeParamSlotLambdaArgs(
        const ast::CallExpr& ce, const ast::MethodDecl* md,
        const std::unordered_map<std::string_view, TypeRef*>& subst);

    // §27.3 (v0.226, #2107): recursively collect the resolved type of every
    // value-carrying `return e;` in a block-bodied lambda body, descending
    // through statement wrappers (do/end, if/elif/else, while, for,
    // try/catch/finally, statement-position case block arms) but NOT into
    // nested lambdas (a nested lambda is an expression value and its own
    // callable — its returns are its own). Used by the no-target block-body
    // return-type inference to (a) pick the first return's type, replacing the
    // old flat first-return scan that missed returns nested below one wrapper
    // level and silently fell back to `int`, and (b) detect §27.3 divergent
    // returns (≥2 value returns whose types are not all the same).
    bool isSoleNamedCandidate(const sema::MethodSymbol* ms);
    void collectLambdaReturnTypes(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts,
        std::vector<TypeRef*>& out);
    void collectLambdaReturnTypeFromStmt(const ast::Stmt* s,
                                         std::vector<TypeRef*>& out);
    // per §27.3: syntactic counts of value-carrying / bare `return`s seen by
    // the last collectLambdaReturnTypes walk (caller resets before the walk).
    int lamScanValueReturns_ = 0;
    int lamScanBareReturns_ = 0;

    // per §24: the payload type of an event-handler call's callee, or null
    // when `callee` is not `<event>.Subscribe/.Add/.Remove`. Used to set
    // pendingLambdaParamType_ before visiting the handler argument.
    TypeRef* eventHandlerPayloadType(const ast::Expr* callee);

    // §21.9 / §17.13 / §2.11 (#949): true when `e` is an `<event>.Subscribe(...)`
    // call. Subscribe returns an `owned Subscription` (a non-trivial-dispose
    // class, stdlib §2.11) but sema does not (yet) type the call result, so the
    // type-based drop/discard checks cannot see it. Recognized structurally so a
    // dropped or discarded Subscription is the hard error §21.9 / §17.13 require.
    bool isEventSubscribeDrop(const ast::Expr* e);

    // §28.9 / §22.5 (issue #1684): does `t`'s class chain make it
    // non-trivial-dispose — a destructor, an owning inline array (§15.1.1),
    // or a non-static `owned` field (declared, or a captured `owned`
    // primary-constructor parameter, §22.10, or of a NON-trivial-dispose
    // type per §28.9's recursive clause), anywhere from `t`'s declaration up
    // through its base classes? A thin wrapper over
    // `common::isNonTrivialDisposeClass` since #2654. The paragraph that
    // used to stand here said the §21.9 bare-discard walk in `visitStmt`'s
    // ExpressionStmt arm was "duplicated rather than shared because that
    // walk is not exposed as a callable predicate" — that walk is gone,
    // collapsed onto the same shared predicate by fix #3588, so there is one
    // body and this claim no longer holds.
    //
    // fix #3647 (§28.9 / §3.6 rule 2, v0.286): takes a `TypeRef` (not a bare
    // `TypeSymbol`) and adopts the widened `TypeRef+SemaContext` overload,
    // so this wrapper's callers see the §28.9 recursive clause and §3.6
    // rule 2's per-instantiation substitution instead of the pre-#3632
    // conservative "any owned field disqualifies" reading.
    bool isNonTrivialDisposeClass(const TypeRef* t) const;

    // §22.5 v0.184 (issue #1684): is `e` a fresh owned-producing expression —
    // `new T()` or a call to an `owned`-returning method — whose produced
    // class type is non-trivial-dispose (isNonTrivialDisposeClass above)?
    // Scoped to the shapes §22.5's "Permitted default-value expressions"
    // actually admits in a default position (no `this`, no locals reach
    // here, so only `new` and a static-factory call are possible producers).
    // Used to reject such a default on a plain (non-`owned`) parameter — the
    // produced instance would have no owner to discharge it.
    bool exprIsOwnedProducerOfNonTrivialDisposeClass(const ast::Expr& e) const;

    // §15.4 (v0.268, fix #2673): for a BORROWING-FAMILY target (`Array<T>`,
    // `Set<T>`, `LinkedList<T>`, `Stack<T>`, `Queue<T>`, and both the key and
    // value positions of `Dictionary<K, V>`), reject every element expression
    // that is a fresh producer of non-trivial-dispose class type — the
    // temporary is disposed at statement end and the collection holds a
    // dangling borrow from birth. No-op for owning-family targets, for
    // trivial-dispose elements, and for borrows. A nested literal is asked at
    // its own element type.
    void checkBorrowingFamilyLiteralElements(
        const ast::CollectionLiteralExpr& cl, const TypeRef* target);
    // The elements it has reported. A literal is asked by each step that gives
    // it a target, and by the literal around it.
    std::unordered_set<const ast::Expr*> freshLiteralElementsReported_;
    // The same elements in the order of their reports, so that a rollback of the
    // diagnostics can take the reports back here as well: an element whose report
    // was rolled back is reported again when its literal is typed for the
    // selected candidate (§22.6 *Lambda-literal arguments*).
    std::vector<const ast::Expr*> freshLiteralElementReports_;
    void forgetFreshLiteralElementReportsFrom(std::size_t mark) {
        while (freshLiteralElementReports_.size() > mark) {
            freshLiteralElementsReported_.erase(freshLiteralElementReports_.back());
            freshLiteralElementReports_.pop_back();
        }
    }
    // The target of a lambda's returned literal is the slot of one member of an
    // overload set that no step ranks or re-types for the selected one (a generic
    // extension block): no fresh element is reported against it. // per §22.6
    bool pendingLambdaLiteralTargetIsGuess_ = false;
    bool freshLiteralElementCheckOff_ = false;

    // fix #10940 (§4.2 *Target-typed integer constants*, §5.1 *Constant
    // narrowing*, §15.4 *Collection literals*, §16.1 *The element type of a
    // range literal*, v0.376): visit ONE element of a collection literal (or
    // one endpoint of a range literal) with the element's DECLARED type as
    // the target the §4.2 widening reads.
    //
    // `elemTy` is the element's / endpoint's declared type — the collection
    // target's element type (§15.4) or the range target's `T` (§16.1). It
    // is carried into the visit as `currentLiteralTargetType_`, so a NESTED
    // literal element (`[[3_000_000_000]]` at `Array<Array<long>>`) is
    // visited against ITS OWN target — the outer element type — and the
    // widening reaches the inner literal's element in turn.
    //
    // The widening itself is `currentLiteralWideningHint_`, the mechanism a
    // typed declaration uses (#184) — the SAME rule, not a second one — and
    // it is applied to the element's OWN integer literal only, so a literal
    // nested deeper keeps today's typing and no overload choice changes
    // (§22.6).
    void visitLiteralElementWithTarget(const ast::Expr& el,
                                       const TypeRef* elemTy);

    // fix #4310 (§5.1/§11.2): the per-ELEMENT type-conformance sibling of
    // checkBorrowingFamilyLiteralElements above. `checkAssignable` performs
    // the §5.1 conversion check (including class→interface §11.2 nominal
    // conformance via `isSubtype`) for a plain variable declaration or an
    // ordinary call argument, but has zero handling for
    // `TypeRef::Kind::InlineArray` — every call site that types a collection
    // literal pre-sets the literal's OWN exprType to the target type
    // (`ctx_.setExprType`) before the general `checkAssignable(ctx_.exprType
    // (*initializer), target, …)` call that follows, so that call trivially
    // compares the target to itself and never descends into the literal's
    // element expressions. This walks the literal's elements (and, for a
    // dict-form literal at a keyed target, its keys) and runs the ordinary
    // §5.1 check on each one individually — recursing for a nested literal
    // element (`[1]Array<IHolder>`) so the same gap one level down is closed
    // too. `target` must already be resolved to the collection's own type
    // (`[N]T` or a §15.4 builtin-collection head); a non-collection or
    // unresolved target is a no-op.
    // `freeTypeParamNames` (narrow #4915): at a generic call's argument, the
    // callee's own unsubstituted method type parameters, forwarded to each
    // element's `checkAssignable` exactly as the argument-level check does.
    //
    // fix #10224 (§15.4, v0.361): this funnel is ALSO where §15.4's
    // INLINE-ARRAY ARITY rule now lives — "The list must contain exactly N
    // elements; mismatch is a compile error" — for a target of the form
    // `[N]T` whose extent is folded. The rule used to sit only in the
    // local-declaration arm of `visitStmt` (the position #950 fixed), so
    // every other position that binds a collection literal to an inline-array
    // target (call-argument, default-parameter-value, return, field/property
    // initializer, assignment, constructor-argument) admitted a mismatched
    // literal. Deciding it here makes the rule uniform, because every one of
    // those positions already runs this function.
    void checkCollectionLiteralElementAssignability(
        const ast::CollectionLiteralExpr& cl, TypeRef* target,
        const std::unordered_set<std::string_view>* freeTypeParamNames =
            nullptr);

    // fix #11481 (§15.4 / §2.8.3 rule 4, v0.377): the ONE
    // collection-literal TARGET check for an argument that reaches a FORMAL.
    //
    // §15.4's rule is POSITIVE and CLOSED — "The target types that admit
    // collection literals are: Inline arrays `[N]T` … `Array<T>`
    // (heap-borrowing) and `OwningArray<T>` (heap-owning); `Set<T>` and
    // `OwningSet<T>` … `Dictionary<K, V>` and `OwningDictionary<K, V>` … Any
    // class that is a sequence-literal target under §15.4.1 …" — and an
    // interface is not on it: a literal has no concrete backing to
    // materialise into.
    //
    // The check used to be a block INSIDE `checkArgsAgainstParams` — the
    // same-module method-call and same-module constructor-call path — so it
    // ran only where that function ran. Every other route by which an
    // argument reaches a formal (the IMPORTED constructor, the PRIMARY
    // constructor, the `base(...)` chain into a primary, the inheritance
    // clause) admitted the literal: the imported constructor's body never ran
    // (a silently wrong value) and the primary constructor's program SEGV'd
    // (#11481). This function is that block, extracted, so the rule is asked
    // ONCE per argument wherever the argument is bound to a formal — no
    // second copy of the rule, and no list of type names: the target
    // question is answered by the shared predicates
    // (`isCollectionLiteralInterfaceTarget` for the interface refusal,
    // `isCollectionLiteralAdmissibleTarget` / `isCollectionLiteralEmptyAdmissibleTarget`
    // for §15.4's closed list and the empty-literal carve-out).
    //
    // Returns TRUE when the argument is a collection literal that the
    // formal's type does not admit — the diagnostic is emitted and the
    // caller must not type the literal again. Returns FALSE when the
    // argument is not a collection literal, or the literal IS admissible at
    // that target (the caller's own element check then runs).
    bool checkCollectionLiteralArgTarget(const ast::Expr& arg, TypeRef* formal);

    // fix #11179 (§15.4 / §27.4, v0.376): the TARGET type of a collection
    // literal, recorded by the position that supplies it BEFORE the literal
    // is visited, so that a LAMBDA element takes its parameter types from the
    // element type. A no-op when `e` is not a collection literal. A position
    // that records nothing leaves such a lambda without a target (§27.4).
    void noteLiteralTarget(const ast::Expr* e, const TypeRef* target);
    // The same for an ARGUMENT, whose target is the callee's formal: a formal
    // that still names a type parameter (the CALLEE's, not a type of the
    // caller's scope) is not recorded.
    void noteLiteralArgTarget(const ast::Expr* e, const TypeRef* formal);
    std::unordered_map<const ast::CollectionLiteralExpr*, const TypeRef*>
        literalTargets_;
    // Visits the elements of `cl` (the VALUES at the dictionary form): a lambda
    // at the element type of the recorded target, any other one with
    // `widenTo`, see `visitLiteralElementWithTarget`.
    void visitLiteralValues(const ast::CollectionLiteralExpr& cl,
                            const TypeRef* widenTo);

    // fix #10522 (§15.4, §5.1, §22.5, §22.10, v0.361): bind a DEFAULT-VALUE
    // expression's COLLECTION LITERAL to the parameter's declared type — the
    // ONE funnel that decides §15.4's admissibility list, §15.4's inline-array
    // arity rule and §5.1's per-element convertibility at a default-value
    // position.
    //
    // A collection literal has NO standalone type (§15.4: "A collection
    // literal has no standalone type. It is well-typed only in a context that
    // provides the target type"), so a default value's literal arrives
    // UNTYPED and every rule decided against the target has nothing to
    // decide. This function supplies the target: it types the literal with
    // the parameter's declared type, reports a target that is not on §15.4's
    // list, and then runs the per-element assignability check (which also
    // carries §15.4's inline-array arity rule).
    //
    // The METHOD / declared-constructor parameter default site has run this
    // since #4332 (§15.4, v0.298); the CLASS primary-constructor parameter
    // default site (§22.10) did NOT, so `class Box(xs: Array<int> := ["a"])`
    // and `class Box(a: [3]int := [1, 2])` were ADMITTED while their method
    // twins were rejected (#10522). One funnel, one rule, one needle.
    //
    // `param` is the PARAMETER (an `ast::Param`): its `type` is the declared
    // type and its `defaultValue` the `:= Expr` default. A parameter with no
    // declared type, no default, or a default that is not a collection
    // literal is a no-op; a literal that already carries a type (a
    // target-aware caller set it) is left alone.
    void bindDefaultCollectionLiteral(const ast::Param& param);

    // stdlib §5 (D7): the source element type T of a LINQ operator/aggregate
    // call whose lambda argument is `(T) -> …` (Where/Select/Count/Any/All/
    // First/OrderBy/…), or null otherwise. Used to set pendingLambdaParamType_
    // before visiting the lambda argument so an untyped LINQ lambda parameter
    // is typed as the element type (its body can then resolve `p.x`).
    TypeRef* linqLambdaElementType(const ast::Expr* callee);

    // stdlib §2.20 / spec §35.2: the parameter type of the function argument
    // of a compiler-provided `Result<T, E>` value-payload combinator —
    // `Map(f: (T) -> U)` / `AndThen(f: (T) -> Result<U, E>)` take T,
    // `MapError(f: (E) -> F)` takes E. Used to set pendingLambdaParamType_
    // before visiting the lambda argument, exactly as the LINQ/event-handler
    // threads above do. Null when the call is not such a combinator.
    TypeRef* resultCombinatorLambdaParamType(const ast::Expr* callee);

    // stdlib §5 / §9.6: the element type T of a LINQ *source* TypeRef (a
    // collection, lazy IEnumerable sentinel, Range<T>, or string). Factored out
    // of linqLambdaElementType so both a LINQ operator's receiver element and a
    // Zip combiner's `other` element (U) can be derived uniformly. Null when the
    // TypeRef is not a LINQ source.
    TypeRef* linqSourceElementType(TypeRef* recvTy);

    // fix #9451 (stdlib §5, v0.360): the `other` argument of the stdlib §5
    // operators `Concat` / `Union` / `Intersect` / `Except` / `Zip` must
    // CONFORM to the DECLARED parameter type `IEnumerable<T>` (or
    // `IEnumerable<U>` for `Zip`). Those operators carry NO MethodSymbol, so
    // §22.5's parameter-driven argument check (`checkArgsAgainstParams`) never
    // runs for them and the argument's type was never checked at all.
    //
    // A member (rather than a file-local helper) because it reads the two
    // element types through `linqSourceElementType` — the ONE definition of
    // "the element type of a LINQ source" — and that helper is private.
    void checkLinqEnumerableOtherArg(const ast::CallExpr& ce);

    // stdlib §5 Combination (#1845): for a `Zip(other, (p, q) => …)` call, return
    // the combine lambda's two parameter types {T, U} — T = the receiver's source
    // element, U = the `other` argument's source element — so an untyped `(p, q)`
    // combiner gets its parameters typed (its body then resolves and its return
    // type R is known). Empty when not such a call.
    std::vector<TypeRef*> zipCombineLambdaParamTypes(const ast::CallExpr& ce);

    // stdlib §5 (#1124): for an `Aggregate(seed, (acc, x) => …)` call, return the
    // fold lambda's two parameter types {TAccum, T} — TAccum = the seed argument's
    // type, T = the source element type — so an untyped `(acc, x)` fold lambda gets
    // its parameters typed (its body then resolves; otherwise codegen emits a
    // `ret void` against the i32 accumulator return type). Empty when not such a call.
    std::vector<TypeRef*> aggregateFoldLambdaParamTypes(const ast::CallExpr& ce);

    // stdlib §4.4 / §4.5 (#8387, #8385; fix-forward #8434, v0.361): for an
    // `Array<T>.Sort(cmp)` / `.Sorted(cmp)` / `OwningArray<T>.Sort(cmp)` call
    // whose argument is a two-parameter lambda, return the comparer's DECLARED
    // formal `(T, T) -> int` — its two parameter types {T, T} (spec §14.5,
    // §27.4) AND its `int` return slot — so an un-annotated `(x, y)` comparer
    // gets its parameters typed in sema and its BODY is judged against the
    // formal's return slot by the house §27.3 target check, exactly as a USER
    // call's function-typed formal is judged (spec §17.12: a `throw` body has
    // the bottom type and reaches any expected type). Null otherwise.
    TypeRef* sortComparerLambdaFormal(const ast::CallExpr& ce);

    // fix #8434 (stdlib §4.4 / §4.5, spec §27.1.1 / §27.3 / §5.1, v0.361):
    // the COMPARER of `Array<T>.Sort(cmp)` / `Array<T>.Sorted(cmp)` /
    // `OwningArray<T>.Sort(cmp)` is the DECLARED formal `(T, T) -> int`
    // (stdlib §4.4's `public method Sort(comparer: (T, T) -> int);` and
    // §4.5's twin). Judge the argument against that formal: a non-function
    // value, a comparer whose parameter count is not the formal's TWO
    // (§27.1.1), and a comparer whose return slot is not the formal's `int`
    // (§27.3 / §27.1.1) are all rejected, with the SAME wording a USER
    // call's function-typed parameter is rejected with.
    //
    // `recvTy` / `head` are the RECEIVER's type and its collection head, as
    // the caller resolved them (the `.` spelling's `colName`, the `?.`
    // spelling's own head) — the caller knows them; this check does not
    // re-derive them. Returns true when the comparer was rejected (a
    // diagnostic was reported).
    bool checkSortComparerFormal(const ast::CallExpr& ce, const TypeRef* recvTy,
                                 std::string_view head);

    // fix #10572 (stdlib §5 / §27.1.1 / §27.3, v0.361): the stdlib §5
    // operator's FUNCTION-TYPED argument — the callback — is the operator's
    // DECLARED formal (stdlib §5: `Where(predicate: (T) -> bool)`,
    // `Select<U>(selector: (T) -> U)`, `Aggregate<TAccum>(seed: TAccum, fold:
    // (TAccum, T) -> TAccum)`, `Zip<U, R>(other: IEnumerable<U>, combine: (T,
    // U) -> R)`, …). The §5 operators carry NO MethodDecl and NO
    // MethodSymbol — the compiler provides them — so §22.5's
    // `checkArgsAgainstParams` never ran for them and their declared formals
    // were never read: a callback whose WRITTEN parameter type contradicted
    // the source element type compiled clean and was then called through the
    // trampoline with the WRONG types (issue #10572: `Array<int>.Select(
    // lambda(x: string) => x)` compiled clean and SEGFAULTED).
    //
    // THIS is the one shared path: the argument is judged with
    // `checkAssignable` — the SAME house check a USER call's function-typed
    // argument is judged with, and the same one #10552's `Sort` comparer
    // family uses — against the formal the §5 signature table
    // (`sema/LinqStdlibOverloads.hpp`'s `kStdlibLinqCallbacks`) declares. One
    // rule, one wording, every operator and every spelling.
    //
    // `argIndex` is the argument's position and `argExpr` the argument
    // itself (the lambda literal). Returns true when the argument was
    // rejected (a diagnostic was reported).
    bool checkLinqCallbackFormal(const ast::CallExpr& ce, std::size_t argIndex,
                                 const ast::Expr* argExpr);

    // §2.3: cache of synthetic TypeSymbol objects for always-available
    // built-in classes (Console, Math, Convert, Environment).
    std::unordered_map<std::string, TypeSymbol*> builtinClassCache_;

    // Return (or lazily create) a synthetic TypeSymbol for a built-in class.
    TypeSymbol* builtinClassSym(std::string_view name);

    // §32.7 / stdlib §10: build a Named TypeRef for a value-builtin resolved
    // by NAME (declaration=null, astNode carries the single-part name). This is
    // the shape codegen's layout keys off to lower IntPtr/UIntPtr to a
    // pointer-sized integer (i64 on host) — a builtinClassSym (Class-kind)
    // declaration would instead lower as a reference pointer. Mirrors the
    // `rb.Pointer` → IntPtr synthesis (fix #985).
    TypeRef* namedValueBuiltinRef(std::string_view name);

    // Slice S29: report when a bare identifier inside a field
    // initializer resolves to a non-static member of the current type
    // (an implicit-`this` reference, forbidden by §22.8). Static
    // members, class constants, enum constants, locals, parameters,
    // types, and free names are all permitted.
    void checkNotInstanceMember(const ast::IdentifierExpr& id, Symbol* sym);

    // §27.4 (v0.183, #1408) / A.7 LambdaDestructure: resolve a destructuring
    // lambda parameter's head to its exact positional-record TypeSymbol
    // (checked against `targetType` when the lambda's expected function type
    // supplies one — §27.4 "no subtype test"; when `targetType` is null the
    // head itself supplies the parameter's type), then bind every (possibly
    // nested) slot as a LocalSymbol into `scope`, typed as the corresponding
    // positional field, mirroring the §19.3 case-pattern destructuring desugar
    // (ExprTypecheck.cpp's CaseStmt/CaseExpr DestructuringPattern handling).
    // Returns a Named TypeRef for the resolved record type, or null when a
    // diagnostic was already reported (unresolved head / class head / target
    // mismatch / arity mismatch).
    TypeRef* bindLambdaDestructure(const ast::DestructuringPattern& dp,
                                   TypeRef* targetType, Scope& scope);

    // §17.11 (#951; enum arm added #3044/v0.242): does `default(T)` have NO
    // well-defined zero value? True for a non-nullable reference type
    // (string/class/interface/function), an enum with no declared constant of
    // underlying value 0, and, recursively, a record any of whose positional
    // fields — or an inline array whose element — is such a type. Nullable
    // types, value primitives, value-builtins, and generic-parameter/unresolved
    // refs return false.
    //
    // fix #3995 (§17.11/§9.7/§3.6 rule 2, v0.294): `incoming` is the
    // instantiation-site substitution environment (`common::RecordSubstEnv`,
    // OwnershipFacts.hpp, #2145) composed IN from an enclosing record frame
    // — mirroring `common::isBorrowBearingRecordCommon`'s own `env`
    // parameter, which the §9.7 borrow-bearing walk threads through its
    // identically-shaped recursion (OwnershipFacts.cpp). Every external
    // caller passes the default `nullptr` (a top-level `default(T)` check
    // has no enclosing frame); the Record and InlineArray arms
    // (ExprTypecheck_Exprs.cpp) compose it internally when recursing into a
    // field/element, so a DELEGATING generic record
    // (`record Outer<T>(In: Inner<T>)`) resolves `Inner<T>`'s own `T` back
    // to the OUTER instantiation's argument, not just a record's OWN
    // directly-bare-parameter fields.
    bool defaultIllFormed(const TypeRef* t,
                          const common::RecordSubstEnv* incoming = nullptr);

    // fix #3044 (§10.4 / stdlib §9.9, v0.242): the ENUM TypeSymbol an
    // expression NAMES as a type (an `E` identifier, or a nested
    // `Outer.Inner`), or null when the expression is not an enum type name.
    // Used to recognise the compiler-provided `E.FromUnderlyingOrNull(value)`
    // static member — a static call, so a receiver that is an enum *value*
    // deliberately does not match.
    const TypeSymbol* enumTypeNamedBy(const ast::Expr& e);

    // fix #3044 (§17.11 / §3.6 rule 2, v0.242): `default(T)` over a bare TYPE
    // PARAMETER cannot be judged in the generic body — "a generic body
    // type-checks under the weakest assumption its constraints establish" — so
    // §17.11's closing rule defers it: "A substitution whose `default` is not
    // well-defined — an enum with no zero-valued constant included — is
    // rejected at the instantiation site (the §3.6 rule 2 pattern)."
    //
    // Deciding that needs two facts that are discovered at different points in
    // one pass, in either order: WHICH parameters a generic body takes
    // `default(T)` of, and WHAT each instantiation substitutes for them. Both
    // are recorded as they are seen and joined once at the end of the pass
    // (`checkDeferredDefaultInstantiations`), so a call that precedes its
    // callee's declaration in source is checked exactly like one that follows
    // it. (Scanning the callee's body AST at the call site would also be
    // order-independent, but the AST has no uniform child enumeration, so a
    // hand-written walk would silently miss whichever node kinds it forgot.)
    struct DefaultTypeParamUse {
        const void* owner;        // ast::MethodDecl / ast::TypeDecl, or (#3644)
                                   // ast::ExtensionDecl
        std::string param;        // the type-parameter name
        SourceLocation loc;       // the `default(T)` site (for the note)
        // #5820 (§17.11 v0.338): true for an UNCONSTRAINED `T` (no `where`
        // item of any kind names it); the join then judges the substitution
        // by defaultIllFormed alone, with the unconstrained wording.
        bool unconstrained = false;
        // #5962 (§17.11 v0.338, §3.6 rule 2): true for a use DERIVED by the
        // join from a call chain (`U.Z<S>()` inside a generic `Y1<S>`), not
        // recorded from a `default(T)` expression; `loc` stays the original
        // `default(T)` site.
        bool derived = false;
    };
    // #5962 (§17.11 v0.338, §3.6 rule 2): joins the call/construction sites
    // whose type argument is a bare type parameter of the enclosing generic
    // owner into derived `DefaultTypeParamUse`s (see the definition).
    void propagateDefaultTypeParamChains();
    struct GenericInstantiationSite {
        const void* owner;        // fix #3719: the ast::MethodDecl being
                                   // called (checkMethodGenericConstraints),
                                   // OR the ast::TypeDecl / ast::ExtensionDecl
                                   // being constructed
                                   // (recordDefaultObligationsForConstruction)
                                   // — must match the corresponding
                                   // DefaultTypeParamUse::owner's kind.
        std::string param;
        TypeRef* arg = nullptr;   // the substituted type argument
        std::string argName;      // its spelling, for the diagnostic
        SourceLocation loc;       // the instantiation site
        // #5962: the generic owners enclosing the site (null outside a
        // method / class), stamped at record time.
        const ast::MethodDecl* inMethod = nullptr;
        const TypeSymbol* inType = nullptr;
        // fix #10893 (§26.4 / §3.6 rule 2, v0.376): the GENERIC EXTENSION
        // BLOCK the site sits in (null outside one). §26.4: the block's
        // parameters "count, for this rule, as parameters of each of its
        // members", so a parameter the substituted element still names is
        // bound by the MEMBER.
        const ast::ExtensionDecl* extDecl = nullptr;
    };
    std::vector<DefaultTypeParamUse> defaultTypeParamUses_;
    std::vector<GenericInstantiationSite> genericInstantiationSites_;

    // fix #5821 (§14.2 two-presentation paragraph, v0.338; stdlib §4.14): a
    // one-argument `new OwningBuffer<T>(n)` in a generic body whose `T` is a
    // bare type parameter in scope. The value presentation's constructor
    // initializes every slot to `default(T)`, so each instantiation whose
    // substituted argument is a value type that is not defaultable is rejected
    // at the instantiation site (checkDeferredOneArgBufferInstantiations). Kept
    // apart from defaultTypeParamUses_ so it neither dedupes against nor
    // changes the verdicts of a `default(T)` use of the same parameter.
    struct OneArgBufferUse {
        const void* owner;        // ast::MethodDecl or ast::TypeDecl
        std::string param;
        SourceLocation loc;       // the constructor call
    };
    std::vector<OneArgBufferUse> oneArgBufferUses_;
    void checkDeferredOneArgBufferInstantiations();

    // Record a `default(T)` over the bare type parameter `param`, owned by
    // `owner` (the method when `param` is method-level, else the enclosing
    // type).
    void recordDefaultTypeParamUse(const void* owner, std::string_view param,
                                   SourceLocation loc,
                                   bool unconstrained = false);
    // Record one type-argument binding of a generic instantiation — a
    // generic METHOD's own call site (ExprTypecheck_Calls.cpp), or, since
    // fix #3719, a generic CLASS/RECORD construction or the extension(s)
    // targeting it (recordDefaultObligationsForConstruction).
    void recordGenericInstantiationSite(const void* owner,
                                        std::string_view param, TypeRef* arg,
                                        std::string argName,
                                        SourceLocation loc);
    // fix #7094 (§17.11 / §2.8.2 clause 2, v0.343): the owner key a
    // CLASS-level generic parameter's site and use are keyed on.
    //
    // A LOCAL class keys both on its `ast::TypeDecl`. An IMPORTED class has
    // no `ast::TypeDecl` at all (#3141: ModuleLoader never assigns
    // `Symbol::decl` for a type across the boundary), so the `TypeSymbol` is
    // the one key the site and the use can agree on across the boundary —
    // and it is the key the loader publishes the imported class's §17.11
    // obligation on.
    const void* classParamOwner(const TypeSymbol* ts) const;
    // fix #7094 (§17.11 / §2.8.2 clause 2, v0.343): record the §17.11
    // obligation an IMPORTED generic CLASS carries — its class-level type
    // parameter's substitution must have a well-defined `default` value —
    // so the end-of-pass join can judge an instantiation site of that class
    // exactly as the same-module typechecker judges it.
    void recordImportedClassDefaultObligation(const TypeSymbol* ts,
                                               SourceLocation loc);
    // fix #7095 (§17.11 / §2.8.2 clause 2, v0.343): record the §17.11
    // obligation an IMPORTED generic METHOD carries, at the call site, for
    // the case the importer's own replay does not reach — an imported method
    // whose body could not be reconstructed has no `ast::MethodDecl`, so the
    // replay (keyed on that decl) records neither the use nor the site.
    // The owner is the imported MethodSymbol, the key the loader published
    // the obligation on.
    void recordImportedMethodDefaultObligation(const ast::CallExpr& ce);
    // fix #5210 residual (§12.7 v0.313, §3.6 rule 2): annotation-only
    // instantiation sites — `var g: G<int>` and `class D : G<int>` — are not
    // recorded by recordDefaultObligationsForConstruction (only `new` calls
    // it).  This records those sites directly for
    // checkDeferredAsOperandInstantiations.
    void recordAnnotationInstantiationSites(TypeRef* rt, SourceLocation loc);
    // §3.6 rule 2 join, run once at the end of the pass.
    void checkDeferredDefaultInstantiations();

    // fix #3719 (§17.11 / §3.6 rule 2, v0.294): every prior call to
    // `recordGenericInstantiationSite` came from a generic METHOD's own call
    // site (ExprTypecheck_Calls.cpp's `checkMethodGenericConstraints`), with
    // `owner` unconditionally the called method's `ast::MethodDecl*`. A
    // `default(T)` obligation recorded against a class-level
    // (`currentType_->decl`, a `TypeDecl*`) or extension-level
    // (`currentExtension_->decl`, an `ExtensionDecl*`, #3644) owner could
    // therefore never match any recorded instantiation site and was dead
    // code since #3044 (issue #3719).
    //
    // Called once per `new T<...>()` against a generic CLASS or RECORD `t`
    // (after its own constructor-argument check), this records ONE
    // instantiation site per class-level type parameter (owner = `t->decl`),
    // and, because an extension shares its target type's concrete binding at
    // the SAME construction rather than at any call site of its own (an
    // extension is never itself "instantiated"), one per LOCAL extension
    // whose target names `t` at matching arity, for each of the target
    // type's bare free-type-parameter POSITIONS (owner = that extension's
    // own `ExtensionDecl*`).
    //
    // Scope (recorded here, not silently narrowed): local (non-imported)
    // extensions only — an imported extension's body is type-checked in its
    // OWN defining module's separate ExprTC pass, so this importing module's
    // `defaultTypeParamUses_` can never hold an entry keyed by that decl
    // pointer regardless of what gets recorded here; and only a target
    // written with a BARE free-parameter identifier at the matching
    // position (§26.4) — a concrete or nested target argument at that
    // position (`extension Box<Array<T>>`) is not a per-instantiation
    // variable at that position and is not walked recursively here.
    void recordDefaultObligationsForConstruction(const ast::NewExpr& ne,
                                                 TypeSymbol* t,
                                                 const TypeRef* rt);

    // fix #2911 + fix #2962 (§17.4 / §3.6 rule 2, v0.241): the generic reach of
    // §17.4's "Degenerate value-type targets" paragraph for a METHOD-level type
    // parameter. "When the target is a generic type parameter, the check applies
    // per instantiation (§3.6 rule 2): `x as T` at an inline-array or unit
    // substitution is rejected at the instantiation site."
    //
    // Same two-facts-discovered-in-either-order shape as the #3044 `default(T)`
    // join above, and it REUSES that join's `genericInstantiationSites_`
    // recording rather than adding a second one — the call-site hook already
    // records every binding, "constrained or not: the obligation comes from the
    // BODY, not from the constraint list". Only the body-side obligation is new.
    //
    // Not gated on any constraint: unlike `default(T)`, whose guarantee exists
    // only under `where T: value`, §17.4's rule is unconditional — an
    // inline-array or unit substitution has no admissible `as` result whatever
    // the parameter's bounds say (unit does satisfy `where T: value`).
    struct AsTargetTypeParamUse {
        const void* owner;   // the ast::MethodDecl whose body holds the `as`
        std::string param;   // the type parameter used as the `as` target
        SourceLocation loc;  // the `x as T` site (named in the diagnostic)
        // fix #9979 (§17.4, §3.6 rule 2, v0.361): a DERIVED use (propagated
        // through a chain of generic instantiations,
        // `propagateTypeParamChains`) names the chain here — empty for a use
        // in the owner's own body.
        std::string via = {};
    };
    std::vector<AsTargetTypeParamUse> asTargetTypeParamUses_;
    // Record that `owner`'s body uses `param` as an `as` target.
    void recordAsTargetTypeParamUse(const void* owner, std::string_view param,
                                    SourceLocation loc);
    // §3.6 rule 2 join, run once at the end of the pass beside the #3044 one.
    void checkDeferredAsTargetInstantiations();

    // fix #5176 (§19.3 v0.310 #5156, §12.7) — the §3.6-rule-2 join for a typed
    // binding pattern `var x: R` whose scrutinee `v` is a bare generic
    // parameter (`v: T` or `v: T?` over a class-level T or a method-level T).
    // §19.3 (v0.310, #5156): "against a reference type R ... a type-parameter
    // scrutinee ... is decided per instantiation ... A `var r: R` arm is
    // rejected at the instantiation site whatever the static answer, as `as`
    // is, the diagnostic naming the explicit box and `where T: class`." The
    // bare `R` arm and a class-headed named destructure are admitted and never
    // selected at a value substitution (an arm that can never match); a
    // destructure's slot bindings are member reads, not rejected at the site.
    //
    // The reuse target is `recordAsTargetTypeParamUse` /
    // `checkDeferredAsTargetInstantiations` (§17.4, #2911) — same per-
    // instantiation posture, the same `genericInstantiationSites_` set as the
    // join table, and the same "a substitution that is itself a bare
    // parameter cannot be judged here" guard (#3044 mirror). The pattern form
    // adds the new direct arm in ExprTC's `case`/`when` typed-binding
    // handler (the existing rejection in lines ~21833 / ~11709 covers a
    // concrete value-primitive or value-record/enum scrutinee; this recorder
    // covers the bare-generic-parameter scrutinee the concrete arm cannot
    // see).
    struct RefTypeBindInGenericCase {
        const void* owner;   // the MethodDecl (method-level T) or TypeDecl
                             // (class-level T) whose parameter `param` is
        std::string param;   // the type parameter used as the scrutinee
        SourceLocation loc;  // the `var x: R` site (named in the diagnostic)
    };
    std::vector<RefTypeBindInGenericCase> refTypeBindInGenericCases_;
    // Record that `owner`'s body holds a typed binding pattern `var x: R`
    // against a scrutinee whose static type is the bare parameter `param`.
    // Matched against `genericInstantiationSites_` at the end of the pass.
    void recordRefTypeBindInGenericCase(const void* owner,
                                        std::string_view param,
                                        SourceLocation loc);
    // §3.6 rule 2 join for #5176 — walks `genericInstantiationSites_` (the
    // existing TYPE- and METHOD-level site set, populated by
    // `recordGenericInstantiationSite` from `new T<...>()` constructor calls,
    // generic method call sites, and, for this fix, generic TYPE-as-static-
    // receiver IdentifierExpr+typeArgs usages) and emits the §19.3 v0.310
    // diagnostic for every site whose substituted argument is a value type
    // (§19.3 / §12.7 / #5156).
    void checkDeferredRefTypeBindInGenericCaseInstantiations();

    // fix #10004 / #10892 / #10893 / #10894 (stdlib §4.19 / spec §3.6 rule
    // 2, v0.376): the §4.19 `FrozenArray<T>` element restriction, as ONE
    // deferred pass over the instantiation sites of a generic TYPE and of a
    // generic METHOD alike.
    //
    // §4.19 restricts `FrozenArray<T>`'s element type T to "sendable value
    // types and `string`", "checked at instantiation per language spec
    // §3.6". §3.6 rule 2 (v0.363) decides WHERE a generic method's own
    // parameter is checked: "a use of a generic method's own parameter ... is
    // checked at each instantiation of the method, a call at explicit or
    // inferred type arguments or a method-reference formation at its type
    // arguments (§27.6) among them." §3.6 rule 2 decides the TYPE's own
    // parameter the same way: "A use of a generic type's parameter, in any
    // member body ... is therefore a requirement of the constructed type,
    // checked at every site that names it whether or not the program reaches
    // that member".
    //
    // The Resolver sees the DECLARATION (the `FrozenArray<T>` spelling over
    // the declaration's own parameter) and PUBLISHES the obligation on the
    // SemaContext (`noteFrozenArrayElement`, keyed on the declaring
    // ast::MethodDecl or on the declaring type); only this pass sees the
    // instantiation sites and their type arguments, so this pass discharges
    // it — the same two-pass split the §17.11 `default(T)` obligation uses
    // (`noteUnconstrainedDefaultParam`).
    //
    // The join re-runs the SAME predicate the declaration-site check reads
    // (`frozenArrayElementVerdict`, sema/FrozenArrayElement.hpp), so the two
    // sites cannot give different answers for the same element type.
    void checkDeferredFrozenArrayElementInstantiations();

    // fix #10004 / #10892 / #10893 / #10894 (§3.6 rule 2, v0.376): the §4.19
    // element OBLIGATION — "the element type must be a sendable value type or
    // `string` at every instantiation that binds the parameter it names".
    //
    // §3.6 rule 2 (v0.363): "a requirement reaches a declaration through a
    // substitution the same way: where a user declaration forms an
    // instantiation at a type argument that is or contains a type parameter in
    // scope — ... a call `Eq<U>(a, b)` in the body of `F<U>` — a
    // requirement of that instantiation ... is decided not at that site but at
    // the instantiations the declaration's own instantiations form by
    // substitution ... `F<R>` at each call where `Eq<R>` would be, THROUGH ANY
    // CHAIN of such declarations".
    //
    // So a generic METHOD `F<T>` whose body calls `Eq<T>(...)` carries `Eq`'s
    // §4.19 obligation on its own `T`, and the rejection lands at `F`'s call
    // sites — the OUTER instantiation, the one whose argument decides the
    // requirement. The FrozenArray sibling of `propagateTypeParamChains`
    // (#9979), which does the same walk for the §9.5/§17.4/§12.7
    // obligations.
    //
    // The scope is the set of parameters in scope where the element was
    // written, each with the owner that binds it: the chain's remaining
    // links. It is what names the owner of a parameter the substituted
    // element still names when the instantiation site's own scope does not
    // bind it (the class-and-method parameters together — #10892's third
    // shape).
    struct FrozenArrayElementUse {
        const void* owner = nullptr;
        const TypeRef* element = nullptr;
        std::vector<FrozenArrayScopeParam> scope;
        // Set for the second obligation the walk carries (§9.7 *borrow-erasing
        // position*, §3.6 rule 2): `element` is the type of a value that the
        // body converts to this type, `Object` or an interface.
        const TypeRef* boxedTo = nullptr;
        SourceLocation useLoc{};
        bool ownerIsType = false;
    };
    // The §9.7 obligations of generic bodies, moved into the walk's list.
    std::vector<FrozenArrayElementUse> borrowErasingUses_;
    void noteBorrowErasingUse(TypeRef* from, TypeRef* to, SourceLocation loc);
    FrozenArrayElement instantiationVerdict(const FrozenArrayElementUse& u,
                                            const TypeRef* substituted);
    // The obligations, the published ones and the DERIVED ones.
    std::vector<FrozenArrayElementUse> frozenArrayElementUses_;
    // One instantiation of a generic declaration: its type arguments, bound at
    // one site.
    struct FrozenArraySite {
        const void* owner = nullptr;
        std::unordered_map<std::string_view, TypeRef*> args;
        SourceLocation loc;
        // The declaration the site sits in: the chain's next link.
        const ast::MethodDecl* inMethod = nullptr;
        const TypeSymbol* inType = nullptr;
        // The GENERIC EXTENSION BLOCK the site sits in (§26.4: "a generic
        // extension block's parameters count, for this rule, as parameters of
        // each of its members"), null outside one. The block's parameters are
        // the MEMBER's parameters, so a parameter the substituted element
        // still names is bound by the member — the chain's next link.
        const ast::ExtensionDecl* extDecl = nullptr;
    };
    std::vector<FrozenArraySite> frozenArraySites_;
    // The §3.6-rule-2 chain walk for the §4.19 obligation.
    void propagateFrozenArrayElementChains();
    // The instantiation sites of the declarations that carry a §4.19
    // obligation: the generic METHOD's call sites (from
    // `genericInstantiationSites_`), the generic TYPE's instantiation sites
    // (from the table the Resolver publishes) and the generic EXTENSION
    // MEMBER's call sites (the block's parameters are bound by the RECEIVER,
    // so the call is the site that binds them — §26.4).
    void buildFrozenArraySites();
    // fix #10893 (§26.4 / §3.6 rule 2, v0.376): the EXTENSION MEMBER's call
    // sites — the block's parameters are bound by the RECEIVER, so the
    // member's call is the instantiation that binds them (§26.4: "checked at
    // each call of the member at the block arguments the receiver binds").
    //
    // The sites are kept in their OWN list, not in `genericInstantiationSites_`:
    // that list feeds the §17.11 / §12.7 / §19.3 joins, and a row added for
    // the §4.19 rule alone would change what those joins decide.
    std::vector<FrozenArraySite> frozenArrayExtensionSites_;
    void recordFrozenArrayExtensionSite(
        const MethodSymbol* ms,
        const std::vector<std::pair<std::string, TypeRef*>>* binding,
        SourceLocation loc);
    // fix #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376): publish the §4.19
    // element obligation for an INFERRED element — `FrozenArray.From(a)`,
    // whose element type is inferred from the source array's element type.
    //
    // §4.19 restricts `FrozenArray<T>`'s element type T to "sendable value
    // types and `string`", "checked at instantiation per language spec §3.6".
    // The bare factory form instantiates `FrozenArray<T>` with T INFERRED
    // from the source array's element type, so the inferred T is the element
    // type this instantiation names — and when that T is a type parameter,
    // the obligation is the DECLARATION's (§3.6 rule 2), discharged at the
    // declaration's instantiations.
    void noteFrozenArrayElementUse(const TypeRef* element);

    // fix #5146 (§12.7/§8.6, v0.309): the generic-carrier half of "Value-typed
    // operands". `v: T` tested with `as` against a CONCRETE REFERENCE target
    // (`v as IShape`) is decided per instantiation (§3.6 rule 2): a reference
    // substitution runs the ordinary runtime cast; a VALUE substitution has no
    // boxing conversion to perform it with, so that instantiation is rejected
    // — the same two-facts-in-either-order join as `AsTargetTypeParamUse`
    // above, but for the OPERAND side rather than the target side, and reusing
    // the same `genericInstantiationSites_` recording.
    struct AsOperandTypeParamUse {
        const void* owner;   // the ast::MethodDecl whose body holds the `as`
        std::string param;   // the type parameter used as the `as` OPERAND
        std::string targetName;  // the concrete reference target's spelling
        SourceLocation loc;  // the `v as ReferenceTarget` site
        // fix #9979 (§12.7, §3.6 rule 2, v0.361): a DERIVED use (propagated
        // through a chain of generic instantiations,
        // `propagateTypeParamChains`) names the chain here — empty for a use
        // in the owner's own body.
        std::string via = {};
    };
    std::vector<AsOperandTypeParamUse> asOperandTypeParamUses_;
    void recordAsOperandTypeParamUse(const void* owner, std::string_view param,
                                     std::string_view targetName,
                                     SourceLocation loc);
    void checkDeferredAsOperandInstantiations();

    // fix #9481 (§9.5, §3.6 rule 2, §14.1, v0.360): the §9.5 requirement
    // carried by a `with` whose SOURCE is a TYPE PARAMETER.
    //
    // §9.5 (v0.360), verbatim: "The source expression must be **record-typed**
    //; `with` produces a copy with the named fields replaced — the original
    // record value is unchanged."  §3.1's taxonomy of kinds has NO kind for a
    // type parameter, so at the DEFINITION site the requirement cannot be
    // judged at all: "A generic body type-checks under the weakest assumption
    // its constraints establish" (§3.6 rule 2), and a requirement "carried by
    // a body's use of a type parameter … belongs to the declaration that
    // declares the parameter and is checked at that declaration's
    // instantiations".
    //
    // So the §9.5 gate DEFERS for a type-parameter source: the use is
    // recorded here and the end-of-pass join
    // (`checkDeferredWithSourceInstantiations`) judges every instantiation —
    // at a RECORD substitution the §9.5 copy is minted (codegen resolves the
    // parameter to its concrete type, `resolveTypeParamRef`), at any other
    // substitution the instantiation is rejected at its site.
    //
    // Same two-facts-discovered-in-either-order shape as the #2911 `as`-target
    // join above, and it REUSES that join's `genericInstantiationSites_`
    // recording — the call-site hook already records every binding, "the
    // obligation comes from the BODY, not from the constraint list".
    struct WithSourceTypeParamUse {
        const void* owner;   // the ast::MethodDecl (a method-level T) or the
                             // ast::TypeDecl (a class-level T) whose body
                             // holds the `with`
        std::string param;   // the type parameter used as the `with` source
        SourceLocation loc;  // the `x with(...)` site (named in the diagnostic)
        const ast::WithExpr* expr;  // the `with` expression itself — its
                                    // TARGETS and their replacement values
        // fix-forward 2 #9481: a DERIVED use (propagated through a chain of
        // generic instantiations, `propagateWithSourceTypeParamChains`) names
        // the chain here — empty for a use in the owner's own body.
        std::string via = {};
    };
    std::vector<WithSourceTypeParamUse> withSourceTypeParamUses_;
    // Record that `owner`'s body holds a `with` whose source's static type is
    // the bare type parameter `param`.
    void recordWithSourceTypeParamUse(const void* owner, std::string_view param,
                                      SourceLocation loc,
                                      const ast::WithExpr* expr);
    // §3.6 rule 2 join: for every instantiation of the declaring method (or
    // type), the substituted type argument decides — §9.5's record-typed
    // source and §9.5's target rule / §5.1's replacement-value rule.
    void checkDeferredWithSourceInstantiations();
    // fix-forward 2 #9481: a site whose type argument is a bare type
    // parameter of the enclosing generic owner forwards every `with` use of
    // the callee's parameter to that owner's parameter (a DERIVED use), so a
    // `with` reached through a chain of generics is judged at the chain's
    // concrete instantiations (§3.6 rule 2).  Fixpoint; run by the join.
    //
    // fix #9979 (§12.7 / §17.4, §3.6 rule 2, v0.361): the SAME walk now
    // forwards the two `as` obligations beside the `with` source's — the
    // `as` TARGET's (§17.4's "Degenerate value-type targets") and the `as`
    // OPERAND's (§12.7's "Value-typed operands") — so all three §3.6-rule-2
    // joins that key an obligation on (owner, param) read their requirement
    // through a chain of generics.  ONE walk, ONE mechanism: the derived
    // uses are judged by the joins themselves, not by a second path.
    void propagateTypeParamChains();
    // fix-forward 2 #9481: the built-in-record `with` checks, shared by the
    // concrete `with` arm (ExprTypecheck_Exprs.cpp) and the join above.
    TypeRef* withBuiltinRecordComponentType(const BuiltinRecordComponent& c,
                                            const TypeRef* rt);
    void checkIntrinsicSpanWithReplacement(const TypeRef* spanTy,
                                           std::string_view head, int slot,
                                           const ast::Expr* value,
                                           SourceLocation valLoc,
                                           std::string_view where);
    // §16.4 / §9.5 (v0.365), #9582: a constant zero written for a component
    // that rejects zero. A value known only at run time is checked by codegen.
    void rejectConstantZeroWith(const BuiltinRecordComponent& comp,
                                const ast::Expr* value, SourceLocation withLoc,
                                std::string_view where);

    // Slice DR1 (§21.7): does control definitely leave this statement
    // list abruptly (return / throw / non-terminating loop) before
    // reaching its end? Conservatively returns true only when certain,
    // so a value-method check that flags `!bodyAlwaysExits` never
    // false-positives on a body that does always exit (modulo the
    // noreturn-call case, which mainstream compilers also flag).
    bool bodyAlwaysExits(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // §29.3: check if a statement list contains any yield return/break
    // (making it an iterator method body that is exempt from DR1).
    static bool stmtsContainYield(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    bool stmtAlwaysExits(const ast::Stmt& s);

    bool armBodyAlwaysExits(const ast::CaseArm& arm);

    // §19.6: exhaustiveness analysis for an EXPRESSION-position `case`.
    // In expression position an unmatched value raises MatchFailureException
    // at runtime; the spec says the compiler WARNS (not errors) when it
    // cannot prove exhaustiveness statically. Statement-position `case`
    // falls through with no action and is exempt (handled in CaseStmt). The
    // analysis proves exhaustiveness for the four spec-listed scrutinee
    // shapes (enum / bool / `closed`-rooted class hierarchy / nullable),
    // and treats an unguarded `_` or unconstrained `var x` arm as a
    // catch-all that is always exhaustive.
    void checkCaseExhaustiveness(const ast::CaseExpr& ce, TypeRef* scrutTy);

    // §19.6 / §35.6 (#2129): the shared exhaustiveness VERDICT. Returns true iff
    // `arms` provably cover every value of the scrutinee. Drives BOTH the
    // expression-position warning (checkCaseExhaustiveness, quiet=false) and the
    // statement-position §21.7 totality analysis (stmtAlwaysExits, quiet=true — a
    // case STATEMENT whose arms are exhaustive AND all diverge is total, since an
    // unmatched value in statement position falls through, §19.6). In quiet mode
    // no diagnostic is emitted and the §5.1 pattern-range side-check is skipped.
    bool caseArmsExhaustive(const std::vector<ast::CaseArm>& arms,
                            const ast::Expr* scrutinee, TypeRef* scrutTy,
                            const SourceLocation& warnLoc, bool quiet);

    // §19.3 "Named destructuring" (v0.334, #2197): resolve a NAMED slot list
    // (`Rect(Width = 3, Height = var h)`) to declaration order so every
    // downstream consumer — sema's own binding walk AND codegen, which both
    // index `subPatterns[i]` POSITIONALLY against `fields[i]` (record) /
    // `payload[i]` (choice) — reads an ordinary positional pattern. The named
    // form is a pure SURFACE over the positional machinery, so normalizing
    // here is what lets the feature need no codegen change at all.
    //
    // `memberNames` is the head's member list IN DECLARATION ORDER (a record's
    // positional fields, or a choice case's payload fields). A pattern with no
    // named slot is left untouched (the whole positional surface). Reports and
    // returns false on an unknown / duplicate name, a mixed positional+named
    // slot list — each naming its rule per §19.3. `headName` is the pattern head, for messages.
    //
    // `ccPayload` is unused since v0.338 (proposal 0183) retired the marked
    // named slot, the only consumer of the head case's payload declaration;
    // the parameter stays so the call sites need no change. // per §19.3
    bool normalizeNamedDestructureSlots(
        ast::DestructuringPattern& dp,
        const std::vector<std::string_view>& memberNames,
        std::string_view headName, const SourceLocation& loc,
        const std::vector<ast::Param>* ccPayload = nullptr);

    // §19.3 L3947 (v0.338, #6045): the TypeSymbol a named-slot head names,
    // resolved in scope, `type` alias followed. Null when unresolved.
    TypeSymbol* resolvePatternHeadTypeInScope(const ast::QualifiedName* tn);
    // §19.3 (v0.338, #6018): the head-kind rules a named slot list must pass
    // that normalizeNamedDestructureSlots never sees, because its callers skip
    // it for an empty member list (an enum head, a private body property).
    // The head's type is `scrutTy` (the scrutinee's resolved type), never a
    // name lookup; a head that does not resolve to it is admitted. Reports and
    // returns true when the named list is refused: an enum head, or a named
    // slot on a non-public member of a record head (judged by
    // checkMemberVisibility, the ordinary §13 rule). Clears the slots' transfer
    // markers on refusal, as normalizeNamedDestructureSlots does.
    bool rejectUnadmittedNamedSlotHead(ast::DestructuringPattern& dp,
                                       std::string_view headName,
                                       const SourceLocation& loc,
                                       const TypeRef* scrutTy);

    // §19.6 (v0.196, #1816): compose a leaf class's ROOT INSTANTIATION — the
    // instantiation of the root declaration `root` that `leaf` derives from,
    // obtained by composing the base-clause substitutions along `leaf`'s
    // single-inheritance derivation chain (unique per §19.6). The result is a
    // Named TypeRef of `root` whose generic args are expressed in LEAF's own
    // type parameters: for `IntBox: Box<int>` it is `Box<int>`; for
    // `L<Y>: M<Y>` with `M<Z>: D<Array<Z>>` it is `D<Array<Y>>`. Returns null
    // when the chain cannot be composed (a missing/unresolved base ref, a
    // generic base link with mismatched arity, a cycle, or `root` not on the
    // class chain) — the caller then falls back to today's name-match. Reads
    // baseTypeRefs (parallel to baseTypes, carrying generic args) and reuses
    // substituteReturnType as the per-level substitution engine.
    TypeRef* leafRootInstantiation(TypeSymbol* leaf, TypeSymbol* root);

    // §19.3/§5.1/§12.9 (v0.196, #1913): project the Named type `sub` — whose
    // declaration is `ancDecl` or a CLASS-chain subtype of it — up to its
    // instantiation of `ancDecl`, expressed in `sub`'s own concrete generic
    // arguments (`Ok<string>` up to `Result` is `Result<string>`). Composes
    // leafRootInstantiation (which walks the class chain) and substitutes
    // `sub`'s actual args. Returns null when the chain cannot be composed or
    // `ancDecl` is not reached as a class ancestor (an interface ancestor, an
    // arity mismatch) — the caller then conservatively admits the pattern.
    TypeRef* projectTypeToAncestorDecl(const TypeRef* sub, TypeSymbol* ancDecl);

    // §19.6 v0.196 (#1874/#1912): does an unguarded typed binding `var x: bt`
    // cover EVERY non-null value of a scrutinee whose instantiation, projected
    // to `bt`'s declaration, is `proj`? (In the same-declaration case `proj` is
    // the scrutinee itself; in the cross-declaration/ancestor case it is the
    // scrutinee projected up the class chain, cf. projectTypeToAncestorDecl.)
    // Arg-SENSITIVE per §12.9: variance-compatible AND — because the "covers all
    // values" proof must hold at EVERY instantiation of the enclosing body
    // (§31.2.1) — a RIGID scrutinee argument is covered only by that SAME rigid
    // parameter, never a ground or other arg. Shared by the same-declaration and
    // cross-declaration disjuncts of checkCaseExhaustiveness's #784 block.
    bool typedBindingCoversAllValues(const TypeRef* proj, const TypeRef* bt);

    // §19.3/§19.5/§5.1/§12.9 (v0.196, #1913): is the typed binding pattern
    // `var x: patTy` a type-test that NO runtime value of scrutinee type
    // `scrutTy` could ever satisfy — because its generic INSTANTIATION is
    // incompatible with the scrutinee? A typed binding binds the matched value
    // at the STATIC type `patTy`, but the runtime type-test erases generic
    // arguments (checks only the class tag), so a wrong instantiation
    // (`var x: Ok<string>` at scrutinee `Result<int>`) would match at runtime and
    // bind `Ok<int>` as `Ok<string>` — a type-safety hole (§5.1: `Result<int>`
    // is not assignable to `Result<string>`; class hierarchies are invariant,
    // §12.9). This is the ADMISSION counterpart of the arg-SENSITIVE §19.6
    // coverage the #1874 exhaustiveness fix installed. Returns true (=> the
    // caller REJECTS) only when incompatibility is PROVABLE on ground structure:
    // `scrutTy` and `patTy` project (through the class chain) to a common CLASS
    // declaration whose invariant arguments are disjoint and neither
    // reference-converts to the other under §12.9. A rigid/free type parameter,
    // an uncomposable chain, an interface common declaration, an unrelated
    // declaration, or any non-class/interface shape yields a CONSERVATIVE accept
    // (false) — never an over-rejection.
    bool typeTestGenericInstantiationImpossible(const TypeRef* scrutTy,
                                                const TypeRef* patTy);

    // §19.3/§5.1/§12.9 (v0.197, #1920): collect every instantiation of the
    // interface declaration `ifaceDecl` that the Named type `classTy` (a class
    // or interface carrying concrete generic args) implements or extends, each
    // re-expressed in `classTy`'s OWN concrete arguments (`Box<string>` over
    // `Box<T>: IBox<T>` yields `IBox<string>`). BFS over the ancestor graph
    // (single class base + interface bases), substituting the carried concrete
    // args at each level; a declaration reached at TWO distinct instantiations
    // (`C<T>: I<T>, I<int>` — the implemented-twice shape) contributes BOTH
    // entries, deduplicated only by structural identity so diamonds are bounded
    // without merging distinct instantiations. Appends to `out`.
    //
    // fix-forward #8534 (§12, v0.361): the walk CUTS a base that re-enters a
    // declaration already on the PATH it was reached through — the §12
    // circular-inheritance rule, applied to the walk itself. Without the cut a
    // GROWING base chain (`interface IA<T>: IA<Array<T>>`) has no finite
    // ancestor closure: every level is a distinct instantiation, so the
    // structural dedup never matches and the walk never returns (MEASURED: the
    // compiler hung >900 s where r30-c1 reports the ill-formed chain and
    // exits 1). The judgement is per PATH, so the two shapes that must keep
    // walking are untouched — the SAME interface at two instantiations
    // (SIBLINGS, each on its own path) and an inherited interface.
    void collectAncestorInstantiationsOf(const TypeRef* classTy,
                                         TypeSymbol* ifaceDecl,
                                         std::vector<TypeRef*>& out);

    // fix #8161 (spec §14.2 *Interface conformance* rule 2 / §14.1
    // *Instantiation and its site*, stdlib §2.8 / §5.1, v0.355): does the USER
    // RECORD element type `elem` satisfy stdlib §5.1's `where T:
    // IComparable<T>` constraint AT THIS INSTANTIATION? The judgement is
    // §12.9's OWN — `collectAncestorInstantiationsOf` above (the §12.9 helper
    // that collects every instantiation of the interface a type reaches, each
    // re-expressed in the type's OWN arguments) — so the constraint check and
    // the §12.9 assignment check cannot disagree. Defined in
    // ExprTypecheck_Calls.cpp; used by the no-selector `Min()`/`Max()` gate
    // on the CONCRETE-collection receiver and by the same gate on the LAZY
    // (`Where(…)`) receiver.
    bool userRecordComparableAtInstance(const TypeRef* elem);

    // fix #8209 (spec §14.2 *Interface conformance* rules 1 and 3 / §14.1
    // *Instantiation and its site*, stdlib §5.1 / §2.8, v0.355): does the CLASS
    // or INTERFACE element type `elem` satisfy stdlib §5.1's `where T:
    // IComparable<T>` constraint AT THIS INSTANTIATION? The RECORD family's
    // twin is `userRecordComparableAtInstance` above; this is its
    // class/interface counterpart, and it answers the SAME two questions in the
    // SAME order:
    //   1. the NAME question — does the element's base closure reach
    //      `IComparable` at all (spec §14.2 rules 1 and 3)? and
    //   2. the INSTANTIATION question — at `elem`'s OWN type arguments, does
    //      the closure reach `IComparable<elem>`?
    // The judgement is §12.9's OWN — `collectAncestorInstantiationsOf` above,
    // the §12.9 helper that collects every instantiation of the interface a
    // type reaches, each re-expressed in the type's OWN arguments — so the
    // constraint check and the §12.9 assignment check cannot disagree.
    //
    // ⚠ BEFORE #8209 the gate asked ONLY the NAME question, so a class
    // implementing `IComparable<int>` satisfied `where T: IComparable<T>` for
    // an element of type `K` — and codegen then dispatched the comparison
    // through `CompareTo(other: int)` with an `other: K` operand: malformed
    // IR ("IR verification failed"), not a diagnostic.
    // Defined in ExprTypecheck_Calls.cpp beside `userRecordComparableAtInstance`.
    bool classOrIfaceComparableAtInstance(const TypeRef* elem);

    // fix #4183 (§14.5 phase 1, §26.5, v0.296/v0.298): the BUILTIN
    // counterpart of collectAncestorInstantiationsOf above. A builtin
    // collection type (`Array<T>`, `IList<T>`, ...) has no TypeSymbol —
    // `declaration` is null — so collectAncestorInstantiationsOf's
    // `baseTypeRefs` walk finds nothing for it; its interface hierarchy is
    // instead modelled by `builtinInterfaceAncestorsOf`
    // (ExprTypecheck.cpp, §26.5's extension-target matcher) — the SAME
    // table checkAssignable's own `variantGenericAssignable` already
    // consults for ordinary `Array<int>` → `IReadOnlyList<int>`
    // assignability (v0.180/#1180). Exposed as a member here (that helper
    // has internal linkage, file-local to ExprTypecheck.cpp) purely so
    // unifyArgSubst's constructed-generic-type case
    // (ExprTypecheck_Calls.cpp) can reuse it — no second, drifting builtin-
    // hierarchy table. `classTy` must be a null-declaration Named builtin;
    // `ifaceName` is the target's simple builtin name (`"IReadOnlyList"`,
    // never alias- or declaration-bearing — builtins are never aliased).
    // Appends every reached ancestor whose name matches (`classTy` itself
    // counts, mirroring collectAncestorInstantiationsOf's "argTy IS the
    // declaration" case) to `out`; `owned` keeps the synthesised ancestor
    // TypeRefs alive for the caller's use of `out`.
    //
    // An instantiation enters `out` once. A type without a declaration (a type
    // parameter, a built-in class) is compared by its name only if `byName` is
    // true; otherwise `IEvent<U>` and `IEvent<V>` count as one, and `out` has
    // the first. A caller that must know that nothing selects one of several
    // instantiations asks by name. The §5.1 conversion does not: when a class
    // lists the pair through a user interface, the itmap of an object holds one
    // table for both, and a view at the second one would call the member of the
    // first. The §14.5 inference does not ask by name either, although two such
    // instantiations leave its parameter undecided.
    void collectBuiltinAncestorInstantiationsOf(
        const TypeRef* classTy, std::string_view ifaceName,
        std::vector<TypeRef*>& out,
        std::vector<std::unique_ptr<TypeRef>>& owned, bool byName = false);

    // fix #4892 (§5.1 reference conversions, §12.9, v0.307): does the
    // user-declared Named type `from` reach an instantiation of the BUILTIN
    // generic interface head of `to` (null declaration, e.g. `IEnumerable<T>`)
    // that converts to `to` under §12.9? Walks `from`'s user ancestors with
    // substitution (as collectAncestorInstantiationsOf), their no-TypeSymbol
    // builtin bases, and the builtin hierarchy table from each. Returns true
    // (conservative accept) when no instantiation of the head is found — base
    // conformance is userTypeImplementsBuiltinIface's question, not this one's
    // — or when an unmodeled builtin base leaves the closure incomplete; false
    // only when every instantiation found is provably incompatible.
    bool userTypeBuiltinInstantiationConverts(
        const TypeRef* from, const TypeRef* to,
        const std::unordered_set<std::string_view>* freeNames);

    // fix #8534 (§14.5 phase 1, §5.1, §12.9, v0.361): collect every
    // instantiation of the BUILTIN generic interface head `headName` (a head
    // with NO TypeSymbol — `IEnumerable`, `IReadOnlyList`, …) that the
    // USER-DECLARED type `from` implements or extends.
    //
    // THE QUESTION. §14.5 phase 1: "a constructed parameter type
    // `G<P1, …, Pn>` unifies component-wise and invariantly against an
    // argument of the same generic type, or against the unique instantiation
    // of `G` that the argument's type implements or extends". When G is a
    // BUILTIN head and the ARGUMENT is a USER class that DECLARES that
    // interface (`class MySeq: IEnumerable<int>` against `xs: IEnumerable<T>`),
    // this is the question — the class's own declared base list names the
    // instantiation.
    //
    // THE WALK. `from`'s user ancestor graph (the one
    // `collectAncestorInstantiationsOf` walks, with the same substitution of
    // each level's concrete args), the declared bases that carry NO TypeSymbol
    // — the BUILTIN interfaces (`nonSymbolBaseRefsOf`) — re-expressed in the
    // level's concrete args, and each of those expanded through the §26.5
    // builtin hierarchy table (`collectBuiltinAncestorInstantiationsOf`).
    // This is the walk `userTypeBuiltinInstantiationConverts` above has
    // always performed, so the §14.5 inference and the §5.1 reference
    // conversion cannot disagree about which instantiations a user type
    // reaches.
    //
    // `out` receives EVERY distinct instantiation reached (the §14.5 "more
    // than one" clause is decided by the CALLER on the count); `owned` keeps
    // the synthesised ancestor TypeRefs alive. `sawUnmodeledBase` (optional)
    // reports that the closure passed through a builtin base whose
    // super-hierarchy the §26.5 table does not model, so the set found may
    // be INCOMPLETE — the §5.1 caller's conservative accept, and a soundness
    // input for a caller that needs the set to be complete. `byName` is that of
    // `collectBuiltinAncestorInstantiationsOf`.
    //
    // fix-forward #8534 (§12, v0.361): the walk CUTS a base that re-enters a
    // declaration already on the PATH it was reached through — the §12
    // circular-inheritance rule, applied to the walk itself. Without the cut a
    // GROWING base chain (`interface IA<T>: IA<Array<T>>`) has no finite
    // ancestor closure: every level is a distinct instantiation, so the
    // structural dedup never matches and the walk never returns (MEASURED: the
    // compiler hung >900 s where r30-c1 reports the ill-formed chain and
    // exits 1). The judgement is per PATH, so the two shapes that must keep
    // walking are untouched — the SAME interface at two instantiations
    // (SIBLINGS, each on its own path) and an inherited interface.
    void collectUserBuiltinInstantiationsOf(
        const TypeRef* from, std::string_view headName,
        std::vector<TypeRef*>& out,
        std::vector<std::unique_ptr<TypeRef>>& owned,
        bool* sawUnmodeledBase = nullptr, bool byName = false);

    // fix-forward #6227 (§22.6, §12.9, v0.339): how `from` reaches the head of
    // the generic `to` (a built-in interface by name, a user generic by
    // declaration), judged on the INSTANTIATIONS it reaches. `OtherArgs`: only
    // at instantiations that do not convert to `to` under §12.9 (`Array<int>`
    // against `IEnumerable<string>`, `Box<int>` against `IBox<string>`) — the
    // certain-mismatch half of `checkAssignable`'s generic-interface arms.
    // `Converts`: a built-in `from` whose §26.5 table reaches a conforming
    // instantiation (`Array<int>` → `IEnumerable<int>`), which the by-name
    // `hasNamedAncestor` walk does not follow. `Unknown` otherwise (no
    // instantiation found, or a closure that is not completely modeled).
    // `NotReached`: a `from` whose table (built-in) or declared closure (§5.1
    // "by declaration or inheritance") is complete and does not name the head
    // (`Array<int>` against `Set<int>`, `class Dog: Animal` against
    // `Task<int>`).
    // Used by §22.6's built-in-reference ranking (ExprTypecheck_Calls.cpp).
    enum class GenericHeadReach { Unknown, Converts, OtherArgs, NotReached };
    GenericHeadReach genericHeadReach(
        const TypeRef* from, const TypeRef* to,
        const std::unordered_set<std::string_view>* freeNames);

    // §14.1/§14.5 phase 1 (#785, #850, #896, #4089/#4183): structurally
    // unify a value parameter's declared type (`pt`, AST) against the call
    // argument's resolved type (`argTy`), binding each method type
    // parameter named in `paramNames` to the matching component of the
    // argument's type — a bare `p: T` binds T; a generic-typed
    // `p: Pair<A, B>` recurses pairwise into the generic args; a
    // constructed `p: G<...>` also unifies against the UNIQUE instantiation
    // of G that argTy's declared type implements or extends, via
    // collectAncestorInstantiationsOf (§14.5's full sentence — see #4183);
    // a function-typed `p: (...) -> ...` unifies component-wise over equal
    // parameter counts only (§14.5/§22.6, #4089). A member function (not a
    // free function) because the constructed-generic-type case needs
    // collectAncestorInstantiationsOf, which is private. `conflicts`
    // (optional) receives the name of any type parameter whose second-
    // occurrence inferred binding is DIFFERENT from the first-occurrence
    // binding.
    //
    // fix #8626 (§14.5 phase 1 + phase 2, v0.357): `bindFunctionReturnSlot`
    // is false for an argument that carries NO return binding of its own —
    // a lambda literal whose body is a bare `null` (§14.5 phase 1: "a bare
    // `null` literal argument is not self-determined and contributes no
    // binding"; phase 2 binds "the lambda's inferred return type", which a
    // bare `null` body does not have). The function-typed formal's RETURN
    // slot then binds nothing; its PARAMETER slots still bind as usual.
    //
    // fix #10499 (§22.6 / §14.5 phase 1, v0.361): `argExpr` is the ARGUMENT
    // EXPRESSION whose static type `argTy` is — at the TOP-LEVEL position
    // only (the recursive calls below pass none). §22.6 (*The argument's
    // static type*): "The argument's static type is its type at the call: a
    // read of a binding §7.4 has narrowed non-null is of its non-nullable
    // type" — so a bare `X` binds the NON-nullable type of a §7.4-narrowed
    // read, not its declared one. `argExpr` is null where that rule does not
    // apply: a `ref`/`out` argument names the binding's declared location
    // (§22.6, §22.3), and a nested position binds the argument's type AT
    // THAT POSITION (§14.5's `Box<Box<X>>` bullet), which no narrowing of
    // the outer read reaches.
    void unifyArgSubst(
        const ast::Type* pt, TypeRef* argTy,
        const std::unordered_set<std::string_view>& paramNames,
        std::unordered_map<std::string_view, TypeRef*>& argSubst,
        std::unordered_set<std::string_view>* conflicts = nullptr,
        bool bindFunctionReturnSlot = true,
        const ast::Expr* argExpr = nullptr,
        // fix #10604 fix-forward (§14.5 *Inputs and phases*, §22.6
        // *Lambda-literal arguments*, v0.363): the argument is a LAMBDA
        // LITERAL. §14.5 phase 1 unifies "each argument whose type is
        // self-determined — every non-function-typed argument, a
        // function-typed value, and a lambda's ANNOTATED parameter types" —
        // so an UNANNOTATED lambda parameter is not self-determined and binds
        // nothing in phase 1 (it takes the type the candidate's row gives it,
        // §27.4), and the lambda's RETURN slot is phase 2's business ("the
        // lambda's inferred return type then unifies against the function
        // type's return position, binding type parameters still free").
        // Without this the phase-1 unification bound a candidate's type
        // parameter from the type the PRE-RESOLUTION visit gave the lambda —
        // ONE member of the overload set's row — so a candidate whose own
        // inference binds the parameter differently was ruled INAPPLICABLE by
        // a §14.1 *Agreement* conflict that depended on the DECLARATION
        // ORDER.
        const ast::LambdaExpr* argLambda = nullptr);

    // fix #10499 (§22.3 / §22.6, v0.361): the ONE predicate for the
    // `ref`/`out` argument-modifier family. §22.6: "a `ref` or `out`
    // argument names the binding's declared location instead (§22.3)" — so
    // the §22.6 *static type* rule (a §7.4-narrowed read is of its
    // non-nullable type) does NOT apply at such a position: the inference
    // binds the argument's DECLARED type there. Shared by the §14.5 phase-1
    // binding sites (ExprTypecheck_Calls.cpp) and the lambda-phase site
    // (ExprTypecheck_Exprs.cpp), so the two cannot drift.
    static bool isRefOutArgModifier(std::string_view m);

    // §19.3/§19.5/§5.1/§12.9 (v0.197, #1920): the INTERFACE-scrutinee
    // counterpart of typeTestGenericInstantiationImpossible. Is the typed
    // binding `var x: patTy` (a class pattern) a type-test that NO runtime value
    // of the generic-interface scrutinee `scrutTy` (`IBox<int>`) could satisfy —
    // because none of the pattern class's implemented instantiations of that
    // interface is compatible with the scrutinee (`Box<string>` implements only
    // `IBox<string>`, disjoint from `IBox<int>` under §12.9)? The erased runtime
    // type-test checks only the class tag, so such a binding would match and
    // bind at a wrong static type. Returns true (=> the caller REJECTS) only for
    // a FINAL pattern class (plain `sealed`, non-abstract — no subclass can add
    // a compatible implementation, §12.4) whose FULL implemented-interface set
    // is disjoint from the scrutinee. A non-final class, an interface pattern, a
    // non-generic or non-interface scrutinee, a class that does not implement
    // the interface at all, or any compatible (incl. rigid/free-parameter)
    // instantiation yields a CONSERVATIVE accept (false) — never an
    // over-rejection.
    bool typeTestInterfaceInstantiationImpossible(const TypeRef* scrutTy,
                                                  const TypeRef* patTy);

    // §19.3/§19.5/§5.1/§12.9 (v0.197, #1927; narrowed/refined #1946): admission
    // of a typed binding `var x: C<A>` (a class pattern) against a generic-
    // interface scrutinee `I<B>`. Returns which rejection (if any) applies:
    enum class IfaceBindReject {
        None,          // admit — the arm is live and soundly matched
        Unreachable,   // C<A> provably cannot conform to I<B> — a DEAD arm (#1920's
                       // non-final counterpart)
        ErasedAmbiguous  // C<A> conforms, but its differing type argument is a
                         // still-ERASED kind (#1939: a function type, inline array,
                         // …) so the runtime `is C<A>` degrades to the class-tag-only
                         // test, AND another instantiation of C also conforms — the
                         // erased test would bind a `C<Q≠A>` value at C<A>.
    };
    // Post-#1843 the runtime `is C<A>` test is PRECISE when every type argument of
    // A carries a runtime identity token (descArgsConcrete / typeRefIdentityToken:
    // a concrete class/record/enum/primitive, recursively) — it then matches only
    // genuine C<A> values, so a live conforming arm is admitted even if C
    // implements I twice (the #1927 over-rejection #1946 removed). It is NOT
    // precise for a still-erased #1939 arg kind (function type, inline array, …):
    // the descriptor collapses siblings, so an implemented-twice / free-parameter
    // sibling would mis-bind — those keep the old uniqueness rejection. An
    // INVARIANT scrutinee interface only (a variant one admits a subtype range — a
    // residual); a rigid/free scrutinee or pattern argument, an imported interface
    // of unknown variance, a non-generic pattern class, or any undecidable match
    // yields a CONSERVATIVE admit (None) — never an over-rejection.
    IfaceBindReject typeTestInterfaceBindAmbiguous(const TypeRef* scrutTy,
                                                   const TypeRef* patTy);
    // Mirror of codegen typeRefIdentityToken/descArgsConcrete: does `t` carry a
    // runtime identity token all the way down (concrete Named/primitive only), so
    // the per-monomorphization descriptor (#1843) distinguishes it from a sibling?
    static bool typeArgRuntimeReified(const TypeRef* t);

    // §19.6 (v0.196, #1874): does an ANCESTOR arm of type `armTy` (an
    // instantiation of `matchTy`, a strict ancestor of the DETERMINED generic
    // leaf `leaf`) cover `leaf`'s sole inhabiting instantiation `leaf<σ>`? The
    // subtype walk (§19.3) lets a pattern naming an ancestor cover a leaf
    // descendant, but for a determined generic leaf that cover is arg-SENSITIVE:
    // the leaf is covered only "by an unguarded type pattern it is assignable to"
    // (§19.6), so the leaf's determined instantiation projected up to `matchTy`
    // (leafRootInstantiation(leaf, matchTy) substituted by σ = `solution`) must
    // be IDENTICAL to `armTy` component-wise. A wrong-instantiation ancestor arm
    // (`Result<string>` at scrutinee `Result<int>`) does NOT cover the determined
    // `Ok<int>`/`Err<int>`, closing the residual the direct-path #1862 fix left
    // in the ancestor branch; a bare NamedPattern ancestor (armTy == nullptr)
    // carries no instantiation and never discharges a determined generic leaf.
    bool ancestorArmCoversDeterminedLeaf(
        const TypeRef* armTy, TypeSymbol* leaf, TypeSymbol* matchTy,
        const std::unordered_map<std::string_view, TypeRef*>& solution);

    // §19.6 (v0.196, #1816 s2): the determination outcome of solving a closed-
    // hierarchy leaf's type parameters against a GROUND scrutinee `S` — the
    // multiplicity of the leaf's inhabiting instantiations at `S`. `NoSolution`
    // (empty set) ⇒ the leaf is uninhabited at `S` and EXEMPT from coverage;
    // `Determined` (a singleton) ⇒ the leaf's obligation is the single admitted
    // instantiation carried in `solution`; `Undetermined` (>1, or undecidable at
    // this decidability level) ⇒ leaf coverage is not pinned here (later lanes).
    struct LeafInstSolutions {
        enum class Outcome { NoSolution, Determined, Undetermined };
        Outcome outcome = Outcome::Undetermined;
        // The sole inhabiting substitution (leaf-param name -> ground TypeRef),
        // populated only when `outcome == Determined`.
        std::unordered_map<std::string_view, TypeRef*> solution;
        // §19.6 (v0.196, #1816 s3): the leaf parameters left FREE after a clean
        // solve — those with NO occurrence in the root instantiation. Populated
        // (in declaration order) only in the free-parameter `Undetermined` sub-
        // case; empty for the undecidable (InvMatch::Unknown) `Undetermined`
        // sub-case. A non-empty list marks the leaf's coverage statically
        // UNATTAINABLE (every substitution inhabits — the opposite of exempt):
        // no type-test arm covers it, only an irrefutable arm does.
        std::vector<std::string_view> freeParams;
        // §19.6 (v0.196, #1816 s4): set by the RIGID-scrutinee solver when the
        // leaf's coverage is statically UNATTAINABLE — either an undecidable
        // rigid-identity component (a ground/composite/different-rigid component
        // of the root instantiation equated against a rigid enclosing parameter,
        // e.g. `IntError: Result<int>` at `Result<T>`) or a free leaf parameter.
        // The leaf is NEVER exempt under a rigid `S`; when this is set the caller
        // records it in the unattainable set (naming `freeParams`, possibly
        // empty). Defaults false — the ground solver never sets it, so s1/s2/s3
        // are undisturbed.
        bool unattainable = false;
    };

    // §19.6 (v0.196, #1816 s2): solve `leaf`'s type parameters against a GROUND
    // scrutinee `scrutTy` (the caller passes the NON-NULLABLE form of `S`).
    // Composes `leaf`'s root instantiation (leafRootInstantiation) and unifies it
    // against `scrutTy` COMPONENT-WISE, INVARIANT, EXACT — no §5.1 conversion and
    // no §12.9 variance step, the syntactic/decidable image of the runtime test.
    // A structural mismatch (distinct ground constructors or ground arguments) or
    // a repeated-parameter inconsistency (`L<Y>: D<Y,Y>` against `D<int,string>`)
    // yields NoSolution ⇒ exempt; a clean solve binding every leaf parameter
    // yields Determined; a leaf parameter left unbound (no occurrence in the root
    // instantiation) or any undecidable component yields Undetermined. The caller
    // MUST gate this on `isFullyGroundTypeRef(scrutTy)` — a rigid `S` is a later
    // lane's domain and this solver does not engage on it.
    LeafInstSolutions solveLeafInstantiations(TypeSymbol* leaf, TypeSymbol* root,
                                              const TypeRef* scrutTy);

    // §19.6 (v0.196, #1816 s4): the NON-GROUND (rigid) counterpart of
    // solveLeafInstantiations — engaged when the scrutinee `S` contains a rigid
    // enclosing-body type parameter (`isFullyGroundTypeRef(scrutTy)` is false),
    // the case the ground solver defers. Matches the leaf's composed root
    // instantiation against `S` under a RIGID-AWARE three-valued identity that
    // keys rigidity SYNTACTICALLY (isInScopeTypeParam — never null-decl
    // typeRefEqual, whose blindness would wrongly solve a rigid equation and
    // reopen the false-exemption hole). A leaf is NEVER exempt under a rigid `S`:
    // an undecidable rigid-identity component (`IntError: Result<int>` at
    // `Result<T>`) or a free leaf parameter sets `unattainable` (coverage
    // statically unattainable — requires a `_` arm, §19.6); a clean determined
    // solve (`Ok<T>: Result<T>` at `Result<T>` ⇒ `T`) is left for the name-match
    // to discharge, so the determined rigid shape stays exhaustive.
    LeafInstSolutions solveLeafInstantiationsRigid(TypeSymbol* leaf,
                                                   TypeSymbol* root,
                                                   const TypeRef* scrutTy);

    // §19.6 (v0.196, #1816 s5): CLAUSE (b) of the determination rule — FILTER
    // the ground solver's sole (Determined) solution `solution` by the leaf's
    // own + every chain-base's SCALAR `where`-constraints (`class` / `value` /
    // `notnull` / `new`; a type-bound `where Y: I` is s6). Returns true iff
    // `solution` PROVABLY violates such a constraint on some decl along the
    // `leaf` → `root` derivation chain — then σ is not a well-formed
    // instantiation (§14.2), the singleton solution set empties, and the caller
    // marks the leaf uninhabited/EXEMPT. Only a PROVABLE violation drops the
    // solution; a satisfied or undecidable constraint keeps it (never a false
    // exemption of an inhabited leaf).
    bool leafSolutionViolatesScalarConstraint(
        TypeSymbol* leaf, TypeSymbol* root,
        const std::unordered_map<std::string_view, TypeRef*>& solution);

    // §19.6 (v0.196, #1816 s5): does a FULLY-GROUND solved type PROVABLY satisfy
    // a `new` constraint (an accessible parameterless ctor / a well-defined
    // default)? Mirrors Resolver::argSatisfiesNew (§14.2 / §17.11). `decided` is
    // set false when unverifiable here — the `new` filter then keeps the
    // solution (never a false exemption).
    bool groundSatisfiesNew(const TypeRef* arg, bool& decided);

    // §19.6 (v0.196, #1816 s6): does a FULLY-GROUND solved type PROVABLY satisfy
    // a type-bound `where Y: I` (§14.2)? Discharged by declaration-based
    // subtyping (isSubtype) on an already-GROUND σ(Y) — a free parameter is
    // NEVER rescued by a census of the bound's conformers (the §19.6 census
    // prohibition). `decided` is set false when unverifiable here — the filter
    // then keeps the solution (never a false exemption; declines D8).
    bool groundSatisfiesTypeBound(const TypeRef* arg, const TypeRef* bound,
                                  bool& decided);

    // §14.2 / §26.4: a clause's type bound at the clause's type arguments; see
    // the definition.
    TypeRef* typeBoundAt(
        TypeRef* bound,
        const std::unordered_map<std::string_view, TypeRef*>& solution);

    // §5.1 / §19 (#1153): range-check each integer `case` pattern constant /
    // range-bound literal against an integer scrutinee's type. A literal that
    // does not fit was silently truncated to the scrutinee width at codegen
    // (litAtWidth) → wrong matches; reject it with the §5.1 narrowing
    // diagnostic instead. Engaged from both the CaseExpr and CaseStmt handlers.
    void checkCasePatternConstantRanges(const std::vector<ast::CaseArm>& arms,
                                        TypeRef* scrutTy);

    // §26.4 (v0.277, #3336): per-`where`-clause-item applicability test for
    // an extension block. Returns true ONLY on a PROVABLE violation
    // (decided = true && !ok); a satisfied/undecidable item keeps. The lookup
    // is intentionally a SILENT applicability filter (§26.5.1 "A `where`
    // clause is an *applicability* filter, never a ranking signal").
    bool extConstraintItemProvablyViolated(
        const ast::ConstraintItem& item, const TypeRef* arg,
        const std::unordered_map<std::string_view, TypeRef*>& solution);
    // fix #10197 (§26.5.1 / §26.4 / §14.2 *A type parameter as the type
    // argument*, v0.361): does the constraint set IN SCOPE of the type
    // parameter `arg` PROVABLY fail to establish the bound `bound`? See the
    // definition in ExprTypecheck.cpp.
    bool typeParamArgProvablyLacksBound(const TypeRef* arg, const TypeRef* bound);
    // §26.4 (v0.277, #3336): per-extension-block applicability test. Walks
    // every `where T: c1, c2` clause and drops the block on any provable item
    // violation. `binding` is the block-level type-param → concrete TypeRef
    // substitution built by collectFreeVarBinding.
    bool extWhereClauseProvablyViolated(
        const ast::ExtensionDecl& decl,
        const std::vector<std::pair<std::string, TypeRef*>>& binding);

    // §19.3 (#1847): validate a TOP-LEVEL bare-identifier `case`/`when` pattern.
    // The grammar leaves a single-/qualified-identifier pattern ambiguous (§A.7):
    // it is a TYPE TEST when the name resolves to a type (or a type parameter,
    // v0.182), a CONSTANT pattern when it resolves to a named `const`, and an
    // ENUM-CONSTANT pattern when it names a constant of the scrutinee enum. A
    // bare identifier that resolves to none of these — a runtime local/parameter/
    // field VALUE, or an entirely unresolved name — is neither a type nor a
    // constant and must be a compile error. Sema previously let it through and
    // codegen's NamedPattern handler returned nullptr ("deferred"): in statement
    // position the arm silently vanished (the mandatory `_` catch-all skipped,
    // §19.6); in expression position `case.end` was left unterminated (malformed
    // IR / ICE). Engaged for a top-level NamedPattern from both the CaseExpr and
    // CaseStmt handlers.
    // `namedSlot` (#6038): the NamedPattern sits after a named slot's `=`, so
    // the value diagnostic names the slot-binding spelling `var w` (§19.3
    // L3951) instead of the top-level guard text.
    void checkTopLevelNamedPattern(const ast::NamedPattern* np, TypeRef* scrutTy,
                                   TypeRef* scrutDecl = nullptr,
                                   bool namedSlot = false);
    // §19.3 L3951 (#6019): a naked identifier directly after a NAMED slot's `=`
    // resolves as at the top level of a pattern, against the slot's declared
    // type. Forwards a NamedPattern sub-pattern of a named slot to
    // checkTopLevelNamedPattern; a positional slot is untouched.
    void checkNamedSlotNakedName(const ast::PositionalPattern& sp,
                                 TypeRef* fieldTy);
    // §19.3 (v0.313, #5188): the scrutinee's DECLARED type for the
    // different-value-type reject — `declaredTypeOf` for a simple local /
    // parameter (a carrier narrowed to a value type keeps its declared
    // Object/interface kind, §12.7 "Value-typed operands"), else `scrutTy`.
    TypeRef* caseScrutineeDeclaredType(const ast::Expr* scrut, TypeRef* scrutTy);
    // §19.3 / Appendix C.1 (v0.313, #5238): the user/imported TypeSymbol a
    // top-level NamedPattern's dotted name denotes, mirroring the resolver's
    // type-position order (§2.2 import alias, §2.7 rule 2 imported-module
    // prefix, this module's own name prefix, an enclosing-type nested path).
    // Null when the name is not a type (an enum constant `Color.Red`, a
    // const, a value).
    TypeSymbol* resolveCasePatternTypeSymbol(
        const std::vector<std::string_view>& parts);

    // §2.7 rule 2 (v0.361): the MODULE-QUALIFIER resolution for a dotted
    // chain's HEAD — the ONE place that decides whether a chain's first
    // segment names a module. §2.7 rule 2: "Otherwise, match the longest
    // dotted prefix of the chain against an imported module's full name (or
    // the current module's). The remainder then resolves against that
    // module's public declarations, continuing as in rule 1. A prefix
    // matching *no* import is an error at `A` (naming the unresolved
    // segment, ...)".
    //
    // Two facts decide the head:
    //   * the head may BE a module name — an imported module's full name, or
    //     the current module's own name; or
    //   * the head may be a PROPER PREFIX of a module name (`A` of the module
    //     `A.B`), and then the chain must CONTINUE that module's path: the
    //     chain's second segment must be the module's second segment
    //     (`A.B.…`), because the REMAINDER resolves against that module's
    //     public declarations. A prefix that continues no module matches no
    //     import, and §2.7 rule 2 makes it an error at the head.
    //
    // `head` is the chain's first segment, `nextSeg` its second (empty for a
    // one-segment chain). `chainHead` says whether the head IS a chain head:
    // §2.7 rule 2 matches a CHAIN's dotted prefix, so a bare name in a value
    // position is not a module-name prefix at all (#10540 made the current
    // module's own arm positional; #10638 does the same for an imported
    // module's proper prefix).
    //
    // The EXACT imported-module-name case (`MathLib` in `import MathLib;`) is
    // the CALLER's: it is a module name in its own right, and whether a BARE
    // use of one is admitted is a separate question (#10638 leaves it open;
    // #10540 answered the current module's own name — a bare use is an
    // "unresolved identifier").
    struct ModuleQualifierMatch {
        // The head names a module the chain resolves against.
        bool namesModule = false;
        // The head is a proper prefix of a module name — §2.7 rule 2's "a
        // prefix matching no import is an error at `A`" is about such a head.
        bool properPrefix = false;
    };
    ModuleQualifierMatch matchModuleQualifier(const std::string& head,
                                               const std::string& nextSeg,
                                               bool chainHead) const;

    // §19.3 / §2.7 rule 2 (v0.361): the HEAD of a QUALIFIED `case` pattern
    // must name something. §19.3: "A destructuring head ... that resolves to
    // nothing, neither to a type (§2.7) nor to a case or constant through the
    // prefix omission of §19.8 and §35.5, is a compile error naming the
    // unresolved name ... An unresolved head is never a silently non-matching
    // pattern."
    //
    // A qualified pattern's head is a CHAIN HEAD (§2.7's table: "a qualified
    // pattern without an argument list, which A.7 reads by what it resolves
    // to, stays a chain head"), so it resolves by §2.7's rules — rule 1 (a
    // bare name: a type in scope, an unambiguous imported bare name, a nested
    // type of the enclosing type) or rule 2 (a module qualifier) — plus
    // §2.2's import alias.
    //
    // `parts` is the pattern's dotted name and `loc` the head's position.
    void checkQualifiedPatternHead(const std::vector<std::string_view>& parts,
                                   SourceLocation loc);
    // §19.3 / §2.7 rule 2 (v0.361): the same check for a QUALIFIED pattern
    // CONSTANT — the shape a `|`-joined alternative list takes (the parser
    // folds a NamedPattern into a single-constant ConstantPattern, §A.7) and
    // the shape a parenthesised constant expression takes. Over an ENUM
    // scrutinee those constants are not visited (they are resolved by name
    // against the scrutinee enum in codegen), so their head is never
    // resolved either.
    void checkQualifiedPatternConstant(const ast::Expr* c);
    // The heads of a `case` arm's pattern constants (the alternative list's
    // members, and a single constant expression).
    void checkQualifiedPatternConstants(const ast::Pattern* p);

    // The #5188 different-value-type reject for a pattern already known to
    // name `ts` (record/enum/choice), against the scrutinee's DECLARED type.
    // §35.5 (v0.340, #6726): the qualified twin of the bare-payload-case
    // refusal (`Outcome.Fetched` with no parentheses).
    void rejectBareQualifiedPayloadCase(const ast::NamedPattern* np);
    // §35.3 (v0.340, #6789): a payload case written bare in value position
    // (`Outcome.Fetched` outside a call's callee) has no meaning.
    void rejectBarePayloadCaseValue(const ChoiceCaseSymbol* cc,
                                    const ast::MemberAccessExpr& ma);
    void rejectOtherValueTypeNamedPattern(const ast::NamedPattern* np,
                                          const TypeSymbol* ts,
                                          const TypeRef* scrutDecl);

    // §19.3 (#1847): shared diagnostic for a top-level bare-identifier pattern
    // that resolves to a runtime VALUE (a local, parameter, or field) rather
    // than a type or constant.
    // `namedSlot` (#6038): see checkTopLevelNamedPattern.
    void reportNamedPatternIsValue(const ast::NamedPattern* np,
                                   std::string_view name,
                                   bool namedSlot = false);

    // §35.5 (v0.200, #2045): find a choice case by bare name on a choice
    // scrutinee's declaration. Returns null when `scrutTy` is not a choice
    // or no case with that name exists. Used by checkTopLevelNamedPattern
    // (payload-free accept / payload-carrying reject) and the CaseExpr /
    // CaseStmt DestructuringPattern handlers (positional payload matching).
    const ChoiceCaseSymbol* findChoiceCaseOnScrutinee(TypeRef* scrutTy,
                                                      std::string_view name);

    // #2219: when a `case` destructuring pattern binds a slot on a GENERIC
    // choice case (e.g. `case r of Good(v) => …` over `Result<int, string>`),
    // the case's payload field's TYPE may name a generic parameter `T` of the
    // choice declaration. That bare `T` must be substituted by the SCRUTINEE's
    // generic argument (`int`) so the slot binding is correctly typed and the
    // arms' common-type computation sees the substituted form. Extended by
    // fix #3898 (§14.1 / §19.3, v0.294) to a GENERIC RECORD's positional
    // field type the same way — a record declaration carries `genericParams`/
    // instantiations carry `genericArgs` in the identical shape, so this one
    // walk serves both `scrutTy->declaration->kind`s (Choice or Record)
    // rather than a second, drifting copy for records. Walks `ty` and
    // substitutes every bare-name TypeRef whose declaration is a
    // GenericParamSymbol of `scrutTy->declaration` with the corresponding
    // entry from `scrutTy->genericArgs`. Recurses into Named genericArgs,
    // InlineArray element types, Function parameter/return types, and the
    // nullable wrapper. Returns `ty` unchanged when no substitution applies
    // (including when `scrutTy->declaration` is a class/interface/enum).
    // Mirrors (the field-walk part of) Resolver::applyGenericSubst +
    // buildBaseGenericSubst — local copy because the ExprTC worker has no
    // Resolver handle (#1621 / §31.2.1 split). #3938 (§19.3 / §14.1,
    // v0.294): NOW threaded into `bindNestedDestructuringNames` — the
    // four caller loops (CaseExpr x CaseStmt, record x choice-payload)
    // pre-populate the nested-pattern worklist with each pending nested
    // pattern's own already-substituted scrutTy (the parent slot's
    // substituted type), and the walk calls this helper to re-substitute
    // the next level's slot types against that scrutTy. Previously the
    // helper was not reached in `bindNestedDestructuringNames` (the walk
    // re-derived each nested pattern's record purely by NAME), so a
    // generic record slot nested one level down (or nested inside a
    // choice-case payload) wrongly admitted a range/relational pattern
    // over the substituted nullable type — see that function's comment
    // for the full rationale.
    TypeRef* substituteGenericFieldType(const TypeRef* ty,
                                        const TypeRef* scrutTy);

    // Slice S21: does a callable with this return-type ascription
    // produce a value? No ascription → no (unit). An ascription that
    // resolves to the unit type → no. Anything else → yes.
    bool returnsValue(const ast::Type* rt);

    // async-readiness 3b (§30.1): compute the return-FORM context and the
    // result-assignability type for an `async` method's body by peeling the
    // task wrapper. `Task` → VoidMethod (no result); `Task<T>` / `OwningTask<T>`
    // → ValueMethod with result type T; everything else → VoidMethod.
    void asyncReturnCtxAndType(const ast::Type* rt, ReturnCtx& outCtx,
                               TypeRef*& outType);

    // Slice S21 (§21.7) return-statement form rules:
    //  - constructor / destructor: `return expression;` is an error.
    //  - value-returning method: bare `return;` is an error.
    //  - unit method: `return expression;` is an error.
    // The "every exit path returns" coverage rule needs flow analysis
    // and is left to a definite-return slice.
    void checkReturnForm(const ast::ReturnStmt& rs);

    // fix #8347 / #8366 (§28.8.1 *The `move` expression* / Appendix A.7
    // `MoveExpr` / §28.3 K3.13 *Marker economy*, v0.355): the `move` marker
    // written on a FRESH PRODUCER at one of the positions §28.8.1's operand
    // rule has not reached yet.
    //
    // §28.8.1 (docs/Bezel_Language_Spec.md:8049), verbatim: "No other operand
    // is admitted (A.7): a fresh producer (a `new` expression, a call returning
    // `owned T`, an owned operator result) needs no marker anywhere (K3.13) and
    // takes none, so `move (new Cell(1))` is a compile error at every
    // position, an `owned` argument and an owned-slot store alike; the remedy
    // is to drop the `move`."  K3.13 (spec:6827): "Fresh producers need no
    // marker anywhere (no live binding is invalidated)."
    //
    // The rule is POSITION-INDEPENDENT, so it is the SAME rule that narrow
    // #7926 already applies at a binding position (a declaration initializer)
    // and that the ownership pass applies at the call-site positions (an
    // `owned` argument, a constructor argument).  This member is the third
    // position family: the positions this lane narrows are
    //
    //   (a) a `return` OPERAND — the `owned` return (issue #8347);
    //   (b) an ASSIGNMENT's right-hand side (issue #8347);
    //   (c) the DISCARD's right-hand side (issue #8366).
    //
    // The diagnostic text is BYTE-IDENTICAL to narrow #7926's, so the one rule
    // speaks with one voice at every position where it fires (and shares the
    // needle "not written on a fresh producer" with the ownership pass's
    // §22.3 call-site twin).
    //
    // `value` is the POSITION's operand expression (the `return` operand, the
    // assignment's right-hand side, the discard's right-hand side).  A null
    // `value`, or a value that is not a `move` over a fresh producer, is left
    // alone: the three ADMITTED operand shapes of Appendix A.7 — an `owned`
    // field of a class instance, a slot of an owning collection, and a bare
    // identifier naming a local binding or `owned` parameter — are NOT fresh
    // producers and keep compiling.
    void checkMoveMarkerOnFreshProducer(const ast::Expr* value);

    // fix #8347 (§28.3's consume table, v0.355): is this assignment's TARGET
    // a LOCAL or PARAMETER binding — the K3.4 position ("a marked binding or
    // assignment transfer — `var y := move x;`, `y := move x;`"), whose
    // Spelling column is `move x`?
    //
    // A target that is a FIELD or an OWNING-COLLECTION SLOT is the K3.1
    // position ("store into an `owned` field or owning-collection slot"),
    // whose Spelling column is "none — the declared slot announces
    // (marker-free)" — issue #8330's owned-slot store, which this lane does
    // not touch. A compound form's target is the same node, so the COMPOUND
    // gate is at the call site, not here.
    bool assignmentTargetIsBinding(const ast::Expr* target);

    // Slice T1: §5.1 numeric/char implicit-widening table. Returns
    // true iff `from` implicitly widens to `to` (both primitives,
    // distinct). Identity is handled by the caller.
    static bool primitiveWidens(PrimitiveType from, PrimitiveType to);

    // fix #4655 (§5.1, v0.307): names the specific §5.1 "never implicit" /
    // "constant narrowing" sub-rule that rejects a Primitive-Primitive pair
    // `checkAssignable` has already determined is neither identity nor a
    // `primitiveWidens` widening — in the spec's own wording — or returns
    // empty when none of the closed-form rules names the pair. `fromExpr`
    // (nullable) is consulted for the constant-narrowing case; see the
    // definition for the precedence rationale.
    std::string primitiveNeverImplicitReason(const ast::Expr* fromExpr,
                                             PrimitiveType from,
                                             PrimitiveType to);

    // fix #4501 (§5.1/§6.2/§17.3/§8.4, v0.306): THE answer to "does §5.1
    // admit an implicit conversion between these two operand types?", asked
    // once for every binary operator that needs it. `typeBinary` carried TWO
    // copies of this question — one in the equality/relational arm, one in the
    // §6.2 arithmetic-promotion arm — and BOTH bailed out on any pair that was
    // not numeric-vs-numeric, which is how `string = 0`, `bool = 0`,
    // `bool = "x"` and `decimal = "x"` reached codegen. Reports and returns
    // true iff the pair is inadmissible; the caller then does its own
    // error-recovery typing.
    //
    // `allowLiteralAdoption` is the §5.1 constant-narrowing escape ("`uint >
    // 1000`"): the equality/relational arm has had it since #1204. fix #4512
    // (§5.1/§6.2, v0.306) enables it for the arithmetic arm too (`ulong +
    // 1000` now admits, matching `ulong > 1000`) and narrows the escape's own
    // predicates (`isLiteralDerivedExpr`, and the true-integer-only target
    // check inside this function) to §5.1's exact domain — see that fix's
    // citation trail for why the escape needed narrowing before it could be
    // safely enabled for a second call site.
    bool reportNoImplicitConversionBetweenOperands(const ast::BinaryExpr& be,
                                                   std::string_view op,
                                                   const TypeRef* lt,
                                                   const TypeRef* rt,
                                                   bool allowLiteralAdoption);

    // fix #4513 (§5.1/§6.2/§6.6, v0.306): the SAME question as above, asked
    // from a position with no `ast::BinaryExpr` to hand — the §6.6 compound-
    // assignment family check (ExprTypecheck.cpp), whose "operands" are an
    // AssignmentStmt's `target`/`value`. The BinaryExpr overload delegates
    // here; `leftExpr`/`rightExpr` are only consulted for the §5.1 constant-
    // narrowing escape's literal-derived test (`isLiteralDerivedExpr`) and may
    // be null (then the escape never applies from that side).
    bool reportNoImplicitConversionBetweenOperands(SourceLocation loc,
                                                   std::string_view op,
                                                   const TypeRef* lt,
                                                   const TypeRef* rt,
                                                   bool allowLiteralAdoption,
                                                   const ast::Expr* leftExpr,
                                                   const ast::Expr* rightExpr);

    // fix #4513 (§3.5/§6.6, v0.306): the §3.5 per-operand-type table's `bool`
    // exclusion from the arithmetic (`+ - * /`) and ordering (`< <= > >=`)
    // families — fix #4500's typeBinary gate, extracted so the §6.6 compound-
    // assignment family check can ask the IDENTICAL question about the SAME
    // (target, right-hand-operand) pair instead of falling through to the
    // §6.6 write-back diagnostic, which names a binary result type (`bool`)
    // the binary path no longer computes for that pair. `+` defers to string
    // concatenation when either operand is `string` (§4.6 is the more
    // specific authority there), exactly as the typeBinary gate does. Reports
    // and returns true iff the pair is excluded; unlike the BinaryExpr call
    // site, the caller here does its own consequence (typeBinary does
    // error-recovery typing; the compound-assignment check just stops).
    //
    // fix-forward #5054 (§6.6/§17.6, v0.307): `allowCharWriteBack` lets the
    // §6.6 compound-assignment / §17.6 increment-decrement callers admit a
    // `char` target against an integer right-hand operand — §6.6's
    // narrow-integer write-back names this pair explicitly ("For a `char`
    // target the §5.2 code-point rules apply: `c += 1` is `c := char(c +
    // 1)`"), so it is NOT one of the pairs §3.5's raw-binary char exclusion
    // covers. A raw binary `char + int` (no compound-assignment desugaring)
    // still passes `false` here and is rejected as before. Bool stays
    // rejected unconditionally in both callers: §6.6/§17.6 name no
    // corresponding bool write-back.
    bool reportBoolOperandExcludedFromArithmeticOrOrdering(
        SourceLocation loc, std::string_view op, const TypeRef* lt,
        const TypeRef* rt, bool allowCharWriteBack = false);

    // Slice T4: is `from` a subtype of `to` — i.e. does `to` appear in
    // `from`'s transitive base-type chain (base class or implemented
    // interface)? BFS, cycle-guarded.
    //
    // fix #4306 (§26.4/§26.5, v0.298): widened from `private` to `public`
    // (bracketed rather than moved, to keep this declaration beside its
    // Slice T4 neighbours) so the free function
    // `selfCallSiblingWhereSatisfiedByCaller` (ExprTypecheck_Calls.cpp,
    // outside this class, in an anonymous namespace) can reuse this EXACT
    // authority for its own `type`-item subtype-entailment check, instead
    // of a second, drifting spelling of the same BFS (§6 in this run's
    // standing lane rules: "is there a fact the compiler ALREADY COMPUTES
    // that decides this? Prefer feeding the existing authority"). No other
    // change — same signature, same body, every existing call site
    // unaffected by widened (never narrowed) access.
public:
    static bool isSubtype(TypeSymbol* from, TypeSymbol* to);
private:

    // fix #3559 (stdlib §5, v0.285): the shared REMOVED-at-v0.284 diagnostic
    // text both `OfType<U>()` typing arms raise — unconditionally, since the
    // member no longer exists. ONE spelling, because two arms reach `OfType`
    // and a message that drifted between them would make a half-fix read as a
    // whole one. (Issue 3440's interim soundness predicate
    // `ofTypeIdentityRelabelIsSound` was deleted with the member: it decided
    // WHICH pairs to admit, and no pair is admitted now.)
    static std::string ofTypeRemovedMessage(const TypeRef* srcElem,
                                            const TypeRef* outElem);

    // #2782 / #2787: does the INTERFACE `argTy` satisfy `where T:
    // IComparable<T>`? Delegates to sema::selfComparableIface — THE one
    // definition of this predicate (TypeResolution.hpp). This was one of three
    // hand-rolled copies until #2787 collapsed them; do not re-inline it.
    //
    // fix #8186 (spec §14.2 rule 3, v0.355): the shared predicate now walks
    // the interface's EXTENSION CHAIN (§14.1's substitution at each level),
    // so `ctx` is threaded through for the substitution's allocations.
    static bool selfComparableIfaceArg(SemaContext& ctx, const TypeRef* argTy,
                                       const TypeSymbol* icomparable) {
        return selfComparableIface(ctx, argTy, icomparable);
    }

    // §8.6 / §5.1 (#1311): does a primitive value type box into a builtin
    // generic interface it implements — IComparable<T>/IEquatable<T> where T
    // is the primitive's own keyword alias (stdlib §9.1–§9.5: every numeric
    // and char primitive implements both; Boolean implements IEquatable<bool>
    // only, NOT IComparable — §9.4)? Recognised by: `to` is a single-arg
    // IComparable/IEquatable whose argument is the SAME primitive as `fromPrim`
    // (no widening — Byte implements IComparable<byte>, not IComparable<int>).
    // Used by checkAssignable (storage boxing) and implicitlyConvertible
    // (argument-to-parameter boxing) so the two paths agree.
    static bool primitiveBoxesIntoBuiltinIface(PrimitiveType fromPrim,
                                               const TypeRef* to);

    // Slices T1/T4: assignability check (§5.1, §7, §12 subtyping).
    // Handles two cases and conservatively skips everything else
    // (mixed primitive/named, generics, null, Object target) so it
    // never false-positives while the type lattice is incomplete:
    //   - primitive → primitive: identity or §5.1 widening.
    //   - named → named (non-generic): identity or subclass/interface.
    // A non-nullable target accepting a nullable source is rejected.
    // `freeTypeParamNames` (#4199): the set of type-parameter names this
    // specific call is entitled to treat as a FREE/rigid variable rather than
    // a concrete type — e.g. the callee method's own still-being-inferred
    // generic parameters at a call-argument check, or the enclosing scope's
    // rigid parameters at a pattern-exhaustiveness check. Null (the default)
    // means NONE — the ground-truth-conservative default every call site
    // that is not explicitly reasoning about a specific free-variable set
    // gets, matching `isFullyGroundTypeRef`'s existing conservative stance.
    // `allowMethodRefOverloadSelection` (fix #4901/#4968-c06, §27.6 v0.307):
    // true (the default) at every ordinary formation site — a `var`
    // declaration, an assignment, a call argument — where #5019/#4978's
    // target-typed overload selection over a bare method-group `fromExpr`
    // is the intended §27.6 behavior. `checkEventHandlerArgument` passes
    // false: an event-handler argument position performs neither a bridging
    // conversion nor an overload search (fix #4968's header comment) — it
    // checks the ONE already-resolved symbol's Function TypeRef, and a
    // caller-supplied opt-out is the only way to keep that position's
    // single-candidate semantics now that `freshReferenceFormation` alone
    // triggers the overload search for every bare/qualified method-group
    // `fromExpr`, formation site or not.
    // §9.7 *borrow-erasing position* (fix #5659, v0.330) — the ONE definition
    // of "a value that holds borrows may not reach a position declared
    // `Object` or an interface type other than `IReadOnlySpan<TElement>`",
    // reached by every route §9.7 names: the implicit conversion
    // (`checkAssignable`), `as` (§17.4), a typed-pattern binding (§19.3), and
    // the receiver of an extension call whose head is `Object` or another
    // interface type. `from`/`to` are the two sides of that conversion; the
    // call is a NO-OP unless `to` is a boxing target (`Object` or an
    // interface) and `from` holds borrows, so an admitted conversion — a
    // `string` at an `Object` parameter, a span at an `IReadOnlySpan<TElement>`
    // position — passes silently. Reports §9.7's own diagnostic, unchanged
    // from the pre-extraction inline form, so every site shares ONE needle.
    void checkBorrowErasingPosition(TypeRef* from, TypeRef* to,
                                    SourceLocation loc);

    // fix #9975 (§5.1, stdlib §4.8, v0.361): `allowDictionaryEntrySource`
    // admits a `DictionaryEntry<K, V>` SOURCE at a position where the
    // standard library DECLARES an entry-shaped parameter — the
    // `ICollection<DictionaryEntry<K, V>>` forms of `Dictionary<K, V>`
    // (stdlib §4.8 / stdlib §1's elision rule): `Add(entry)`,
    // `Contains(entry)`, `Remove(entry)`. Every other conversion site
    // refuses the entry, because §5.1's closed table has no record→primitive
    // row. The flag is set by the ONE call site that knows the position is
    // entry-shaped (`checkBuiltinCollectionCallArgs`), never by a caller that
    // merely holds an entry; the same call site also sets it when the call
    // has ALREADY been refused, so that a refused call keeps one diagnostic.
    void checkAssignable(
        TypeRef* from, TypeRef* to, SourceLocation loc,
        const std::string& what, const ast::Expr* fromExpr = nullptr,
        const std::unordered_set<std::string_view>* freeTypeParamNames =
            nullptr,
        bool allowMethodRefOverloadSelection = true,
        bool allowDictionaryEntrySource = false);
    // The rows of §5.1 that `checkAssignable` applies first. A pair that no
    // row refuses is then put to the declared-supertype relation
    // (sema/DeclaredSupertypes.hpp) by `checkAssignable` itself.
    void checkAssignableRows(
        TypeRef* from, TypeRef* to, SourceLocation loc,
        const std::string& what, const ast::Expr* fromExpr,
        const std::unordered_set<std::string_view>* freeTypeParamNames,
        bool allowMethodRefOverloadSelection,
        bool allowDictionaryEntrySource);

    // fix #11335 (§5.1 / §12.9 / §27.1.1, v0.376): does the SOURCE's return
    // slot type REACH the TARGET's return slot type — the relation §27.1.1's
    // second bullet asks ("the value's return type must reach the target's by
    // a reference conversion")?
    //
    // WHY IT IS ASKED. §27.1.1's mint/lend bullet refuses a LENDING value at
    // a mint-announcing target "although the types convert" — so the
    // diagnostic that names that reason is the right one only where the types
    // DO convert. Where they do not, the refusal is the ordinary §5.1 one and
    // the house §5.1 sentence is the right one.
    //
    // THE MODEL. The ASSIGNMENT path's own: `checkAssignable` decides a
    // reference assignment by the same two house questions this asks, so the
    // two read ONE model and cannot drift —
    //   * a USER-declared source must CONFORM to the target interface
    //     (§14.2 rule 1 — `userSourceConformsToGenericTarget`), and
    //   * a BUILT-IN source must REACH the target head (§12.9 —
    //     `variantGenericAssignable`).
    //
    // A target with NO type arguments (a bare `Task` / `OwningTask`) is
    // reached by nothing but its own family — and §27.1.1's family arm
    // already governs that shape — so this answers false there.
    //
    // WHY IT IS A DISPATCH OF ITS OWN (the third relation that answers "do
    // the types convert?"): see the definition's comment in
    // src/sema/ExprTypecheck.cpp — it asks §27.1.1's OWN covariant
    // return-slot rule, which the assignment path's slot relation (an
    // INVARIANT relation for a generic instantiation) cannot answer.
    bool returnSlotReaches(const TypeRef* from, const TypeRef* to,
                            const std::unordered_set<std::string_view>*
                                freeTypeParamNames);

    // fix #10520 (§5.1 "Reference conversions" / §12.9 / §22.6 stage 3,
    // v0.363): does §5.1's conversion table REFUSE a conversion from `from`
    // to `to`, where `to` is a BUILT-IN GENERIC instantiation (a built-in
    // head carrying type arguments)?
    //
    // THE MODEL (fix #6312, v0.338). §5.1 lists no conversion into a
    // built-in generic COLLECTION, SPAN or ITERABLE-INTERFACE instantiation
    // from a primitive (`string` included) or from a user-declared type:
    // none is a base class of a value or a user type; a primitive conforms
    // only to its compiler-provided interfaces (§11.8), never a collection
    // interface; `string` implements exactly `IEnumerable<char>` (spec §4.6;
    // the `String` class's own declaration, stdlib §9.6), and §12.9's
    // variance is for reference-typed arguments
    // only, so no other instantiation; and a span (stdlib §4.14, §4.15) is
    // no user type's base or interface.
    //
    // WHY IT IS ASKED FROM TWO PLACES (fix #10520, v0.363). The ASSIGNMENT
    // path asks the question and REFUSES the pair; the OVERLOAD path's
    // applicability ladder could not ask it, because the model lived INLINE
    // in `checkAssignable` and reported a diagnostic. The ladder needs the
    // QUESTION as a pure predicate: a pair the table refuses is a candidate
    // CERTAINLY inapplicable (§22.6 stage 3), so the call is §22.6's error
    // when no candidate survives. ONE model, two callers — the same shape
    // `checkAssignable` itself now asks.
    bool builtinGenericTargetUnreachable(const TypeRef* from,
                                          const TypeRef* to);

    // fix #10799 (§5.1 "Reference conversions" / §4.6 / §14.2 *Interface
    // conformance* rule 5, stdlib §9.6, v0.363): the POSITIVE form of the
    // model `builtinGenericTargetUnreachable` refuses — does a BUILT-IN
    // source CONFORM to a BUILT-IN GENERIC target, by the standard
    // library's own declaration?
    //
    // spec §4.6: "`string` implements `IEnumerable<char>`"; the `string`
    // keyword's class is declared (stdlib §9.6) as `public class String:
    // IEnumerable<char>, IComparable<string>, IEquatable<string>`; and spec
    // §14.2 *Interface conformance* rule 5 reads a primitive's conformance
    // off exactly that declaration. The comparison family of the same
    // declaration is decided by the §8.6 BOXING predicate
    // (`primitiveBoxesIntoBuiltinIface`).
    //
    // The two callers read ONE model: `checkAssignable` (the assignment path
    // and the single-candidate argument check) asks the REFUSAL
    // (`builtinGenericTargetUnreachable`) and the §22.6 overload grid asks
    // this, so a pair the assignment path admits is a pair the grid admits.
    bool builtinSourceConformsToGenericTarget(const TypeRef* from,
                                               const TypeRef* to);

    // fix #10830 (§5.1 "Reference conversions" / §12.9 / §14.2 *Interface
    // conformance* rule 1, v0.363): the answer §5.1's "a type to an interface
    // it implements or conforms to" row gives for a USER-DECLARED source at
    // a BUILT-IN GENERIC target — the POSITIVE form of the question
    // `builtinGenericTargetUnreachable` refuses, for the source shape that
    // model leaves to this question.
    //
    // THE TWO FACTS. §14.2 *Interface conformance* rule 1 decides the first
    // ("T is a class that lists I (or any interface extending I) in its
    // inheritance clause, that inherits from a class which conforms to I, or
    // that conforms implicitly") and §12.9 decides the second (the
    // type-argument variance on the matched instantiation). Both are read
    // through the house predicates the ASSIGNMENT path already reads —
    // `userTypeImplementsBuiltinIface` (the #1935 walk over the source's
    // transitive declared-base closure) and `userTypeBuiltinInstantiation-
    // Converts` (the #4892 variance check) — so this predicate is the
    // ASSIGNMENT path's own rule, factored out.
    //
    // WHY IT IS ASKED FROM TWO PLACES. The ASSIGNMENT path asks it and
    // REFUSES the pairs it does not admit; the §22.6 OVERLOAD GRID asks it
    // and ADMITS the pairs it does — the grid's own classifier
    // (`classifyArg` → `implicitlyConvertible`) had no arm for a user-declared
    // source at a built-in generic target at all, so it refused a conversion
    // the assignment path admits (issue #10830). ONE model, two callers — the
    // same shape `builtinGenericTargetUnreachable` and
    // `builtinSourceConformsToGenericTarget` established.
    //
    // `freeNames` is the caller's own free type-variable set (#4199): the
    // grid has none (it passes null), so a target element that still names a
    // type variable is judged by the conservative ground truth.
    struct UserGenericConformance {
        // §14.2 rule 1: the source DECLARES the head — directly, or through
        // a base that declares it.
        bool declares = false;
        // §12.9: the source reaches the target's INSTANTIATION.
        bool reaches = false;
    };
    UserGenericConformance userSourceConformsToGenericTarget(
        const TypeRef* from, const TypeRef* to,
        const std::unordered_set<std::string_view>* freeNames = nullptr);

    // fix #8687 / #10470 (§5.1, §3.6 rule 2, §14.2, §22.5, §22.10, v0.361):
    // the #8687 GATE — a CONCRETE PRIMITIVE source into a BARE type-parameter
    // target — shared by the TWO optional-parameter default sites: a method /
    // constructor parameter (§22.5) and a class primary-constructor parameter
    // (§22.10). ONE predicate, both sites: the two sites differ only in
    // WHETHER the §14.1 deferral applies, and the gate is the part they
    // share.
    //
    // §5.1's implicit-conversion list names a type parameter only as the
    // SOURCE of a conversion: no row converts a concrete type to a type
    // parameter. A constraint ADMITS substitutions (§14.2) and creates no
    // conversion, and §3.6 rule 2 type-checks a body under the WEAKEST
    // assumption its constraints establish — so a default value of type
    // `int` is not assignable to a parameter typed `T` under ANY constraint
    // (`string` is admitted under `notnull`, a record under `value`, no
    // primitive at all under `class`).
    //
    // The two tests mirror the #4810 arm's own, so the arm this unblocks is
    // the arm that decides the verdict and owns the wording:
    //   * the TARGET is a bare `Named` ref with no owning declaration and no
    //     generic arguments, never an alias-qualified built-in (§2.2, #5241),
    //     whose head name is one of the enclosing scope's own type parameters;
    //   * the SOURCE is a concrete primitive — the `Object` spelling is the
    //     boxing target, not a source.
    //
    // Everything else keeps the §14.1 deferral: #2926 measured a false
    // reject at the field site when the deferral was dropped wholesale
    // (`public V: U := Box.Noop;` reached checkAssignable's
    // Function→non-Function arm), and the same deferral guards these sites
    // for the same reason. A source that is itself a type parameter
    // (`z: T := x`), a `default(T)` (§17.11), or a concrete class/record
    // (#5469) is NOT this arm's trigger set and stays deferred.
    bool paramDefaultIsPrimitiveIntoTypeParam(
        const TypeRef* paramType, const TypeRef* defaultType) const;

    // fix #10470 (§22.10 "Primary constructors" / §22.5, v0.361): the
    // primary-constructor parameter DEFAULT site — the class header's
    // `:= Expr` defaults (§22.10) — visited and checked for a class
    // declaration. ONE function, every class: the top-level declaration
    // (`visitTopDecl`) and a NESTED class declaration
    // (`visitMember`'s `NestedTypeMember` arm) both call it, because a
    // nested class's header defaults are the same §22.10 position and the
    // same §22.5 rule.
    void visitPrimaryCtorDefaults(const ast::TypeDecl& td);

    // §5.1 "Constant narrowing" (#2925) — the ONE definition of the rule, for
    // every §5.1 conversion site. Verbatim (v0.240):
    //
    //   "**Constant narrowing.** An expression of integer type that is a
    //    **compile-time constant** ([§17.14]) implicitly converts to any
    //    integer type whose range contains its value: `var b: byte := 50;`,
    //    `Set(level: byte)` called as `Set(3)`, and enum constants of the
    //    underlying type ([§10.2]) are all well-typed by this rule. A constant
    //    whose value does not fit the target's range is a **compile error** at
    //    the conversion site — never a silent truncation. The rule applies to
    //    constants only; a run-time `int` value still requires the explicit
    //    `byte(x)` narrowing of [§5.2]. Collection-literal element typing
    //    ([§15.4]) and default-argument typing use this same rule."
    //
    // Re-types `fromExpr` to `to` when the rule applies and returns the new
    // source type; returns `from` unchanged otherwise (an out-of-range constant
    // and a non-constant both fall through to checkAssignable's §5.1
    // rejection — never a silent truncation). Called from checkAssignable
    // itself so the POPULATION is "every §5.1 conversion site", not a
    // hand-maintained list of statement kinds.
    TypeRef* narrowIntConstantToTarget(const ast::Expr* fromExpr,
                                       TypeRef* from, TypeRef* to);

    // fix-forward #6853 (§17.5, §16.6, §5.1, v0.340): is `recv` a range
    // LITERAL that admits an integer operand of primitive type `operand` that
    // does not convert to the literal's element type (every endpoint's type
    // widens to it, or all endpoints are constants that fit it)? Interpretation recorded on
    // spec-question #6897 (see the definition). False for anything else, so
    // the caller's ordinary §5.1 check against `T` still decides.
    bool rangeLiteralAdmitsIntegerOperand(const ast::Expr* recv,
                                          PrimitiveType operand);

    // §25.2 "the ordinary argument rules" / §5.1 "Constant narrowing" (#5063,
    // v0.307): does a PRIMITIVE operand of static type `at` (from expression
    // `operandExpr`, when known) match a PRIMITIVE operator/parameter type
    // `pt`? Identity and §5.1 numeric widening always match. When
    // `allowConstantNarrowing` is set and neither applies, an in-range
    // compile-time integer CONSTANT operand additionally narrows to `pt` —
    // §25.2: "a derived-typed operand satisfies a base-typed parameter by the
    // ordinary argument rules," and §5.1: constant narrowing "applies at
    // every position where this section's implicit conversions apply … and
    // it participates in overload-resolution applicability." Delegates to
    // narrowIntConstantToTarget — the ONE §5.1 implementation — rather than
    // duplicating its range table; `operandExpr` may be null (an operator's
    // non-constant operand, e.g. a compound assignment's target, which is
    // never itself a constant), in which case narrowing is simply
    // unavailable and only identity/widening are tested. Shared by
    // findBinaryOperator (ExprTypecheck_Exprs.cpp) and the compound-
    // assignment Named-target operator search (ExprTypecheck.cpp) so the
    // two candidate-matching copies ask the SAME primitive-operand question.
    bool primitiveOperandMatchesParam(const ast::Expr* operandExpr, TypeRef* at,
                                      TypeRef* pt, bool allowConstantNarrowing);

    // §14.1 (#2926): does `t` mention a generic type parameter that is still
    // UNSUBSTITUTED at this point — one of the enclosing type's (currentType_)
    // or the enclosing method's (currentMethodDecl_)? Such a slot's real type
    // is only known at the instantiation, so `checkAssignable`'s contract —
    // "conservatively skips everything else … so it never false-positives
    // while the type lattice is incomplete" — says do not judge it here.
    // Uses the SUPERSET walk `refOutParamTypeMentionsTypeParam`, the same one
    // §22.3's ref/out deferral uses for the same reason (#1756: a narrower
    // guard is what made that check false-reject and get reverted four times).
    bool mentionsUnsubstitutedTypeParam(const TypeRef* t) const;

    // fix #10453 / #10462 (§5.1, §3.6 rule 2, §14.2, v0.361): the #5469
    // FORWARD direction — a CONCRETE type SOURCE at a BARE type-parameter
    // TARGET — as ONE predicate.
    //
    // THE RULE. §5.1's implicit-conversion list is CLOSED and names a type
    // parameter only as the SOURCE of a conversion; no row converts a
    // concrete type — a class, a record, an enum or a choice — to a bare
    // type parameter. A constraint ADMITS substitutions (§14.2) and creates
    // no conversion, and §3.6 rule 2 type-checks a generic body under the
    // WEAKEST assumption its constraints establish — so the initializer must
    // be assignable to EVERY admitted substitution, and a record is not one
    // of them under `value`, `class` or `notnull` (a `string` is admitted
    // too), nor under an interface or a class bound.
    //
    // WHY IT IS A PREDICATE AND NOT A Wording. `checkAssignable`'s #5469 arm
    // already decides this rule and already owns its wording; the defect
    // (#10453) is that the three initializer sites whose §14.1 deferral
    // (#2926) skips the whole `checkAssignable` call — the class field
    // initializer, the auto-property initializer and the optional-parameter
    // default (§22.5) — never REACHED that arm, because a bare `T` mentions
    // an unsubstituted type parameter. This predicate is the arm's own
    // trigger set, factored out so those sites can ask the SAME question
    // instead of re-deriving it.
    //
    // fix #10462 (§5.1, §3.6 rule 2, §14.2, v0.361): the SOURCE test now
    // names EVERY CONCRETE type kind — a class, a record, an ENUM and a
    // CHOICE — not only a class and a record. The arm's trigger set was
    // narrower than the rule the arm itself states: §5.1's list names a type
    // parameter only as the SOURCE of a conversion, so no row converts an
    // enum or a choice to a bare type parameter either, and §3.6 rule 2's
    // weakest assumption applies to them as it does to a record — an enum is
    // not one of the admitted substitutions under `notnull` (an `int` is
    // admitted too), nor under `value` (an `int` is admitted too), nor under
    // `class` (no enum is a class), nor under an interface or a class bound
    // (a conforming class is admitted too); a choice is not one of them
    // under `notnull` or `value` (an `int` is admitted too), nor under
    // `class` (no choice is a class), nor under an interface or a class
    // bound (a conforming class is admitted too) — and §35.10 records that
    // no choice is defaultable, so `default(T)` is no remedy for a choice
    // either. The widening is therefore ONE predicate change, and it reaches
    // every site at once: the #5469 arm itself (the local-variable site) and
    // the three initializer sites, whose narrow gate asks this same
    // predicate.
    //
    // The TARGET test mirrors the #4810 arm's: a bare Named ref with no
    // owning declaration and no generic arguments, never an alias-qualified
    // built-in (§2.2, #5241), whose head name is one of the enclosing
    // scope's own type parameters. The SOURCE test is the #5469 arm's: a
    // Named ref WITH a declaration whose declaration is a CONCRETE type — a
    // class, a record, an enum or a choice. An INTERFACE is NOT one of
    // them: §5.1's "a type to an interface it implements" row and the
    // interface-to-extended-interface row both have an interface as the
    // TARGET, and an interface names no value of its own, so the arm leaves
    // it as it was.
    bool sourceIsConcreteTypeIntoBareTypeParam(const TypeRef* from,
                                                const TypeRef* to) const;

    // §14.1 / §12.9 (#4199): the SET of type-parameter names in scope at the
    // current position — the enclosing type's (currentType_), the enclosing
    // method's (currentMethodDecl_), and an enclosing extension's target-type
    // parameters (§26.4/#3083, the same rule `isExtensionTargetTypeParam`
    // tests one name at a time). Ground truth for "is a Named TypeRef with a
    // null declaration a genuinely FREE/rigid type variable, or a
    // null-declaration stdlib builtin that merely has the same shape" — see
    // `isFreeGenericTypeVarRef` (ExprTypecheck.cpp): a bare Named TypeRef with
    // no declaration is NOT sufficient on its own (issue #4199 — ~50 stdlib
    // builtins, e.g. `Task`, `Exception`, `IDisposable`, resolve to exactly
    // that shape, per `isFullyGroundTypeRef`'s own comment a few hundred
    // lines above: "a null-declaration stdlib builtin ... treated as
    // non-ground" — the SAME ambiguity that function already resolves
    // conservatively).
    //
    // Deliberately a SEPARATE small scan from `mentionsUnsubstitutedTypeParam`
    // (not a shared refactor of it): that function answers a boolean
    // "mentions any" question via `refOutParamTypeMentionsTypeParam` and its
    // existing callers/behaviour are out of this fix's scope; this one needs
    // to RETURN the set so `variantGenericAssignable`'s recursion can test
    // membership at arbitrary nesting depth.
    std::unordered_set<std::string_view> currentScopeGenericParamNames() const;
    // fix #6530 (§3.6 rule 2 / §14.1, v0.355): is `t` — a bare,
    // declaration-less, single-part Named type — a TYPE PARAMETER in the
    // enclosing scope?
    //
    // THE QUESTION IS ABOUT THE SCOPE, NOT ABOUT THE NAME. A declaration-less,
    // single-part `Named` TypeRef is ambiguous between "a reserved builtin"
    // and "a type parameter" (BuiltinRegistry.hpp says so, and explains that
    // CODEGEN has no choice but to ask it negatively — "not a builtin name,
    // therefore a type parameter" — because codegen has no scope to consult).
    // SEMA DOES have a scope: §14.1 makes the type parameters in scope at a
    // declaration the enclosing type's and the enclosing method's own (plus an
    // enclosing extension block's, §26.4). So the POSITIVE test for "a type
    // parameter" is `isInScopeTypeParam`, and the name-keyed test is the wrong
    // SHAPE for it — measurably so: a type parameter named `Range` or `Guid`
    // (both reserved builtin names) was read as the builtin, and every guard
    // keyed on that read rejected valid generic code.
    //
    // BUT THE SCOPE ALONE IS ALSO A NAME TEST. §14.1 has two types spelled
    // alike in one body: a built-in `Guid` read off a NON-generic class's field
    // or return type reaches the body of `class Box<Guid>` / `F<Guid>` with the
    // same spelling as the parameter, and treating it as the parameter makes
    // every guard below fail OPEN on a real `Dictionary<Guid, int>` (`d[0]`
    // compiled and threw KeyNotFoundException). So the positive answer
    // additionally requires `TypeRef::isResolvedTypeParam` — the resolver's
    // own record that THIS spelling bound to a type-parameter marker.
    //
    // The registry test survives as the FALLBACK for an unstamped TypeRef:
    // a name the registry does not know is not a builtin, so it is a
    // type parameter (or an unresolved name, which fails open too). That keeps
    // #6500's own rule — a MISSED built-in name costs a rejection that does
    // not fire rather than one that fires falsely — so the ONLY behaviour this
    // changes is the shape it is meant to change.
    //
    // ONE helper, three call sites: the #6500 range-index guard
    // (ExprTypecheck_Exprs.cpp), the `in` operator's key-slot check
    // (#6527/#6535, same file) and the index-argument check's
    // unsubstituted-parameter walk (#7064/#6319, same file) all asked the
    // name-keyed question, and all three over-rejected identically.
    bool isInScopeTypeParamRef(const TypeRef* t) const;
    // fix #6530 (§3.6 rule 2 / §14.1, v0.355): the #7064/#6319 walk — does
    // `t` still carry an UNSUBSTITUTED type parameter anywhere (a bare one,
    // `property [i: T]` in a generic class, or one EMBEDDED in a constructed
    // type)? Was a file-static in ExprTypecheck_Exprs.cpp; promoted to a
    // member so its leaf test can ask the SCOPE (`isInScopeTypeParamRef`)
    // instead of the name.
    bool containsUnsubstitutedTypeParam(const TypeRef* t) const;
    // Sibling of `isExtensionTargetTypeParam` (which tests one name) that
    // collects EVERY name the same walk would recognize, for
    // `currentScopeGenericParamNames`'s extension arm.
    void collectExtensionTargetTypeParamNames(
        const ast::Type& target,
        std::unordered_set<std::string_view>& out) const;

    // fix #4810 (§14.2): does the named type parameter carry ANY `where`-
    // clause constraint in the current enclosing type/method/extension
    // declaration? The #4810 arm rejects primitive-literal initializers into a
    // type-parameter-typed storage slot at the DECLARATION (per the issue
    // body's "unconstrained type parameter" wording), but the spec's
    // instantiation-time check (§14.2: "operations that copy T (assignment,
    // parameter passing by value, returning by value) are checked at
    // instantiation") deliberately keeps the CONSTRAINED case as a deferred-
    // to-instantiation conversion; the deferred-to-instantiation path is the
    // one an existing test (`generic_ref_out_exact_unification_1686__…`) pins
    // and the fix's narrow issuance must not collide with. Answering "does
    // ANY `where T: …` clause in scope name this param?" is enough — a clause
    // for a name means the parameter is constrained and we skip; absent any
    // clause the parameter is unconstrained and we fire.
    bool isCurrentScopeTypeParamConstrained(std::string_view name) const;

    // fix #8808 (§14.2 *Type-parameter bounds*, §5.1, §3.6 rule 2, v0.361):
    // does the ENCLOSING scope's constraint set make the type parameter `from`
    // a SUBTYPE of the type parameter `to`?
    //
    // §14.2 *Type-parameter bounds* (`where T: U`): "a substitution S for `T`
    // satisfies `where T: U` exactly when S is non-nullable and is a *subtype
    // of* the substitution for `U` — identical to it, a class derived from a
    // class substitution (§12), or a type conforming to an interface
    // substitution — and by these three relations only". So inside the body, a
    // `T`-typed value IS a `U`-typed value when the scope declares `where
    // T: U` — and the relation is DIRECTIONAL: `where T: U` says nothing about
    // `U`'s value being a `T`.
    //
    // The relation is read over the SAME three sources `inScopeTypeParam-
    // ConstraintKinds` reads (§14.2's clauses live on the enclosing method's
    // AST, on the enclosing type's `GenericParamSymbol`s — the channel that
    // also covers an IMPORTED enclosing type — and on the enclosing
    // extension's AST), and it is TRANSITIVE: `where T: V where V: U` makes a
    // `T`-typed value a `U`-typed value (§5.1's type-parameter row says the
    // bound is reached "directly or through a `where T: U` chain").
    //
    // Only a bound that names a TYPE PARAMETER of this scope counts: a class
    // or interface bound (`where T: IFoo`) is §5.1's "a type parameter to an
    // interface or class its constraints guarantee conformance to" row, not a
    // type-parameter-to-type-parameter relation, and it is not this
    // predicate's question.
    bool typeParamIsSubtypeOfTypeParam(std::string_view from,
                                        std::string_view to) const;

    // fix #10072 (§26.4 *Type-parameter binding*, §5.1, §3.6 rule 2, v0.361):
    // the IDENTITY of a type-parameter spelling in this scope, and the
    // BLOCK-VOCABULARY spelling of it.
    //
    // §26.4 *Type-parameter binding*: "In the extended type's argument
    // positions, each bare single-segment non-nullable identifier introduces
    // a fresh block-level type parameter — *always*, shadowing any
    // same-named type in scope". So inside a generic EXTENSION block the
    // SAME type is spelled TWO ways: the block's fresh name
    // (`extension Pair<P, Q>`) and the EXTENDED TYPE's own name
    // (`class Pair<K, V>`) — and the compiler keeps the extended type's
    // name where the block's own signatures use the block's name
    // (`this.a` over `class Pair<K, V>` reads as `K`, and `K` is NOT a
    // type name in scope inside the block: `x: K` there is "unresolved type
    // name `K`"). The two vocabularies denote ONE type at the SAME
    // argument position and DIFFERENT types at different positions, so a
    // name-keyed comparison cannot decide "the same type" across them.
    //
    // The answer is therefore keyed by ARGUMENT POSITION:
    //   "p<i>"  — the type at argument position `i` of the extended type
    //              (the block's fresh parameter there, or the extended
    //              type's own parameter — §26.4 binds one type per
    //              position);
    //   "x<i>"  — the extended type's own parameter at position `i` where
    //              the head binds a CONCRETE type, so the parameter's type
    //              is that composite and not a bare parameter at all;
    //   "m<n>"  — the enclosing METHOD's own type parameter `n` (a third
    //              vocabulary, with no relation to the other two);
    //   "n<n>"  — a block parameter bound at a NESTED argument position
    //              (§26.4: the binding applies "at any nesting depth"),
    //              which has no position on the extended type;
    //   ""      — the spelling is not a type parameter of this scope, or it
    //              is a spelling the two vocabularies share at DIFFERENT
    //              positions (the block's scope resolves it to the block's
    //              parameter while the compiler's member-access spelling
    //              carries the extended type's) — such a pair is left
    //              alone rather than decided on a name that does not
    //              decide the question.
    // Outside an extension block the scope has ONE vocabulary, and the
    // token is the name itself.
    struct TypeParamIdentity {
        std::string token;      // "" = not decidable here
        std::string blockName;  // the block-vocabulary spelling ("" if none)
    };
    // fix #10106 (§26.4, §14.1, v0.361): `ref` is the type the spelling was
    // read from. Its BINDER — the declaration that owns the type (a member
    // of the extended type, a member of ANOTHER extension block, or the
    // block's own text) — attributes a spelling the vocabularies share; see
    // `typeParamSpellingBinder`. Null = no binder known (the name decides).
    TypeParamIdentity typeParamIdentity(std::string_view name,
                                        const TypeRef* ref = nullptr) const;

    // fix #10106 (§26.4 *Type-parameter binding*, v0.361): WHICH declaration
    // bound the type-parameter spelling `ref` carries, inside the extension
    // block `extDecl` over `currentType_`. Decided by OWNERSHIP (the TypeRef
    // or its `ast::Type` node is one of a declaration's signature types,
    // compared by POINTER), never by a source position:
    //   * Extended — a member signature (or base clause) of the EXTENDED
    //     type, local or imported: the extended type's own parameter;
    //   * OtherBlock — a member signature of ANOTHER extension block over the
    //     same type (`otherBlock`): that block's head binds the spelling;
    //   * Block — any other type node (written in this block's text: §26.4
    //     resolves it in the block's scope, the method's own parameters
    //     first);
    //   * Unknown — a node-less type no declaration owns.
    struct TypeParamBinder {
        enum class Kind { Unknown, Block, Extended, OtherBlock };
        Kind kind = Kind::Unknown;
        const ast::ExtensionDecl* otherBlock = nullptr;
    };
    TypeParamBinder typeParamSpellingBinder(
        const TypeRef& ref, const ast::ExtensionDecl* extDecl) const;

    // fix #6295 item 1 (§14.2, §27.6, stdlib §2.2, v0.355): does the type
    // parameter `paramName` satisfy the SELF-RECURRENT bound `where T:
    // IComparable<T>`?
    //
    // §14.2 *A type parameter as the type argument* case 1: "The argument is
    // a type parameter `P` ... the constraint is decided at that site, by `P`'s
    // own constraints. `P` satisfies the constraint exactly when its
    // constraints guarantee it at every substitution they admit, as a matter
    // of language rule — an ordinary interface's conforming set is open, so an
    // interface bound excludes only what a language rule excludes."
    //
    // §14.2 *Interface conformance* rule 6: "`T` is a type parameter whose
    // constraints guarantee conformance to `I`: a type-bound constraint naming
    // `I` or an interface extending `I`".
    //
    // §14.2 *Conditionally-admitted members* rule 2 states the shape outright:
    // "`Array<T>.Sort()` is rejected in a body whose `T` is unconstrained and
    // admitted under `where T: IComparable<T>`, as `x.CompareTo(y)` on a
    // `T`-typed `x` would be."
    //
    // THE ONE WALK. `forEachConstraintBound` is the routine the compiler
    // already uses to read what a type parameter's `where` clause establishes
    // (the #484 member-through-constraint resolver, §11.8's static-operator
    // lookup, §14.2's collection view). A second walk would be a second,
    // drifting answer to the same question.
    //
    // `paramRef` is the parameter's OWN resolved reference (the type argument
    // the caller read), so the bound's argument is compared with it — a bare
    // type-parameter reference has no declaration, so `Resolver::typeRefEqual`
    // (a declaration compare) would equate ANY two of them; the same-scope
    // compare reads the head spelling instead (#6315).
    bool typeParamSatisfiesSelfComparable(std::string_view paramName,
                                           const TypeRef* paramRef);
    // fix-forward #8198 (§14.2 *A type parameter as the type argument* case
    // 1 and *Interface conformance* rules 1, 3 and 6, §26.5.1, v0.355): do
    // the DECLARED constraints of the type parameter `paramName` guarantee
    // conformance to the self-parameterised interface `target<P>` (`P` the
    // parameter itself, `paramRef` its own resolved reference)? Rule 6: "a
    // type-bound constraint naming I or an interface extending I, or a class
    // bound naming a class that conforms to I under rule 1, directly or
    // through a `where T: U` chain" — so a bound reaching `target<P>` through
    // its declared bases (each level instantiated at its own arguments)
    // guarantees it; a bound reaching only `target<X>` for another `X` does
    // not (invariance, §12.9). The same walk as
    // `typeParamSatisfiesSelfComparable`, three-valued: `Undecided` where a
    // base on the path is not readable, so the §26.5.1 caller KEEPS the
    // candidate it cannot prove inapplicable.
    enum class SelfBoundVerdict { Guaranteed, NotGuaranteed, Undecided };
    SelfBoundVerdict typeParamGuaranteesSelfInterface(
        std::string_view paramName, const TypeRef* paramRef,
        TypeSymbol* target);

    // fix #9585 (§14.2 *A type parameter as the type argument* case 1,
    // v0.361): the DECLARED constraint kinds of the type parameter `name` in
    // scope — the three §14.2 sources, the ones `forEachConstraintBound` and
    // `linqElemTypeParamClauseUnsatisfied` read:
    //
    //   * the enclosing METHOD's own `where` clauses (its AST — always
    //     local);
    //   * the enclosing TYPE's parameter clauses, read off its sema
    //     `GenericParamSymbol::constraints` (§14.2 #3146) — populated for
    //     LOCAL and IMPORTED types alike, so an imported enclosing type's
    //     clauses are decided here too, not deferred;
    //   * the enclosing EXTENSION's `where` clauses (its AST — always
    //     local).
    //
    // The result feeds `sema::typeParamGuarantees` (sema/GenericParams.hpp)
    // — the ONE authority for §14.2 case 1, shared with the DECLARATION site
    // (#5998's `paramGuarantees` in TypeResolution_Checks.cpp).
    TypeParamConstraintKinds inScopeTypeParamConstraintKinds(
        std::string_view name) const;

    // fix #9981 (§14.2 *A type parameter as the type argument* case 1 and
    // *Type-parameter bounds*, v0.366): do the constraints in scope guarantee
    // that the type parameter `name` is a non-nullable value type — by its own
    // `where name: value`, or because it is a subtype of a parameter that has
    // one (`where T: U where U: value`)?
    bool typeParamGuaranteesValue(std::string_view name) const;

    // fix #4229 (§31.2.1 / §12.7 / §2.8.3 rule 4 / §17.4, §19.3, v0.300): does
    // `t` mention a free/rigid type parameter of the ENCLOSING scope anywhere —
    // the shape (`Named` + no decl + no args + non-empty head) used as a proxy
    // by the file-local `refMentionsTypeVariable` (~7448) is ALSO the shape
    // every null-declaration stdlib builtin (`Task`, `Exception`, `IDisposable`,
    // `Mutex`, `Semaphore`, `DateTime`, `TimeSpan`, `Guid`, `StringBuilder`,
    // `Random`, `File`, `Path`, `IntPtr`, `CString`, ~50 names — #4229) takes
    // after type resolution, so the structural guess returns TRUE for those
    // builtins and the #1927/#1939/#2006/#2012/#2018 erasure guards silently
    // admit `MyExc<Task>` arms / `Wrap<Task>` `is` tests / `var x: Wrap<Task>`
    // case bindings at a non-distinguishable runtime descriptor (the
    // §2.8.3 rule 4 confusion class). The fix: thread the actual declared
    // names in via `currentScopeGenericParamNames()` and reuse
    // `refOutParamTypeMentionsTypeParam`'s exact-match walk — the same authority
    // `mentionsUnsubstitutedTypeParam` (line ~3805) and
    // `variantGenericAssignable`'s `freeNames` set (#4199) already trust, so
    // a null-declaration builtin that isn't one of the enclosing scope's
    // generic parameters returns FALSE here, and the downstream guard proceeds
    // to its reification check (#2022's `typeArgRuntimeReified`).
    //
    // Used by the catch-arm surface (#1939, ExprTypecheck.cpp ~17400),
    // `typeTestInterfaceBindAmbiguous` (#1927, ExprTypecheck.cpp ~7691), the
    // plain `is`/`as` surface (#2006, ExprTypecheck_Exprs.cpp ~2409), and the
    // value-form case binding (#2018, ExprTypecheck_Exprs.cpp ~10360).
    bool refMentionsTypeVariable(const TypeRef* t) const;
    // Sibling of `refMentionsTypeVariable` for the value/expression `case`
    // handler — was `typeTestTargetMentionsTypeVariable` in
    // ExprTypecheck_Exprs.cpp's anonymous namespace, identical defect class.
    bool typeTestTargetMentionsTypeVariable(const TypeRef* t) const;

    // Slice S18: a condition must be `bool` (§21.2 if, §21.3 while,
    // §20 if-expression). Only flags when the condition has a resolved
    // type that is not bool — conditions whose type isn't yet
    // inferred (unresolved identifiers, un-typed calls) are left alone
    // so this pass never produces false positives on incomplete typing.
    // fix #10026 (§21.2 / §4.1, v0.361): the kind set is every resolved
    // kind, not only the primitive ones — a class, a record, an enum, a
    // user-declared unit-returning call, a function value or an inline array
    // condition is the same §21.2 rejection as an `int` condition, and was
    // reaching codegen (where the IR verifier aborted the compile) before.
    void checkConditionIsBool(const ast::Expr& cond, std::string_view ctx);

    // §22.16 (v0.361, #10037 / #10057): the ONE §22.16 CLAUSE gate. A
    // clause's expression must be of type `bool` (§4.1 — no truthiness), and
    // the `invariant(E);` member's predicate is a clause too (§22.16 "Class
    // invariants" — "checked under this section's clause rules"), so both
    // sites share this gate and the same diagnostic, reported at the
    // expression's own span.
    //
    // The kind set is every RESOLVED kind, not only the primitive ones (a
    // class, a record, an enum, a choice, a unit-returning call, a function
    // value, an inline array, a type parameter is the same §22.16 rejection
    // as an `int`); `Kind::Error` is the one kind left alone — the type did
    // not resolve, so the resolution diagnostic is the report and a second
    // one here would only cascade.
    //
    // `subject` names the thing whose type is checked and is the subject of
    // the diagnostic: "a contract clause's expression" at a `requires`/
    // `ensures` clause, "an invariant member's predicate" at an `invariant`
    // member.
    void checkClauseExprIsBool(const ast::Expr& e, std::string_view subject);

    // §21.5 (v0.201, #2051): reject a loop label that duplicates the label of an
    // enclosing loop in the same callable ("labels do not shadow"). No-op for an
    // unlabeled loop (empty `label`). Call before pushing onto loopLabelStack_.
    void checkLoopLabelShadow(std::string_view label, SourceLocation loc);
    // §21.5 (v0.201): resolve a `break`/`continue` target. `label` empty is the
    // unlabeled form (innermost loop, offset 0). A labeled form resolves against
    // the enclosing loop labels: unknown → error naming the labels in scope;
    // otherwise sets `offsetOut` to the nesting distance from the jump to the
    // target (0 = innermost) for codegen. Applies the §31.2 finally-boundary rule
    // to the resolved target (labeled or not). Precondition: loopDepth_ > 0.
    void checkLoopJumpTarget(std::string_view label, bool isBreak,
                             int& offsetOut, SourceLocation loc);

    // §20: type the `if` expression `x if c else y` with the COMMON type
    // of its two branches and record it on `e`. A branch whose type is
    // null (a bottom-typed `throw`/diverging expression) imposes no
    // constraint — the result type is the other branch's. When both
    // branches have resolved types, the common type is the one the other
    // widens/subtypes into; if neither converts to the other (e.g. a
    // primitive vs a class, as in the `throw E if c else x` shape), no
    // common type exists and a clean §20 type error is reported instead
    // of letting codegen build an ill-typed PHI and crash. Returns the
    // common TypeRef (already set on `e`), or null when none exists.
    void typeConditional(const ast::ConditionalExpr& cnd, const ast::Expr& e);

    // §19 + §20: type a `case` EXPRESSION with the COMMON type of its
    // (non-diverging) arm bodies and record it on `e`. Mirrors
    // typeConditional but folds over N arms: a bottom-typed (`throw` /
    // diverging) arm leaves its body's type null and imposes no constraint;
    // the result is the common type of the value-producing arms. When two
    // value arms have no common type (neither widens/subtypes into the
    // other), a clean §20 error is reported instead of letting codegen build
    // an ill-typed result PHI and crash. When EVERY arm diverges, the case
    // produces no value and no type is recorded.
    void typeCase(const ast::CaseExpr& cse, const ast::Expr& e);

    // §20: the pairwise common type of two branch/arm types — the one the
    // other widens (§5.1) or subtypes (§12) into. Returns null when neither
    // converts to the other (no common type). Shared by typeConditional and
    // typeCase so the `if`-expression and `case`-expression common-type
    // rules stay identical. Conservative (mirrors checkAssignable) so it
    // never false-positives while the type lattice is incomplete; an
    // Error-kind input yields the other operand (don't cascade), and an
    // `Object` operand is the universal common supertype.
    TypeRef* commonTypeOf(TypeRef* a, TypeRef* b);
    TypeRef* commonTypeOfArms(TypeRef* a, TypeRef* b);
    // #11323: the type of a join (`if`, `case`, `??`) of function values is
    // the type of one arm. Where that is a written type and another arm is
    // an inferred one, the join is inferred too, and keeps the cell of the
    // inferred arm (`TypeRef::inferredReturnNotDecided`).
    TypeRef* joinedFunctionType(TypeRef* joined, const TypeRef* a,
                                const TypeRef* b);

    // §20 *Bare `null`* (v0.360): the join a bare-`null` branch/arm takes
    // part in. A bare `null` "imposes no constraint of its own: it
    // target-types to the **nullable form** of the other branches' common
    // type" — so the result of the construct is the NULLABLE FORM of the
    // common type of the branches that are not a bare `null`. `otherCommon`
    // is that common type: the `if` expression's other branch
    // (typeConditional) or the `case` expression's fold over its non-`null`
    // arms (typeCase). Returns the nullable form of `otherCommon`, or null
    // when there is no other branch (an all-`null` arm set has no type and
    // is a compile error — §20). Shared by the two spellings so the
    // `if`-expression and `case`-expression joins apply ONE rule.
    TypeRef* nullableFormOf(TypeRef* otherCommon);

    // §31.2.1: nearest common base of the types listed in a multi-type catch
    // arm binding (`var e: T1, T2, ...`). Returns the TypeRef to use as the
    // binding's static type: the most specific Named type that is a base of
    // every listed type. When no user-declared common base exists (e.g. all
    // types directly inherit a built-in like `Exception`), the built-in base
    // TypeRef is returned. Returns null if the types are empty or unresolved.
    //
    // §31.2.1 *Interface arm types* (v0.376): a list naming an INTERFACE
    // binds at `Exception` — "an interface listed in a binding alternative
    // counts as `Exception` in the nearest-common-base computation" — so the
    // interface case is answered before the NCB search runs.
    TypeRef* catchArmNcb(
        const std::vector<std::unique_ptr<ast::Type>>& types);

    // §31.2.1 *Interface arm types* (v0.376): is the resolved arm type an
    // interface? A user interface (and the built-in `IFailure` marker) carries
    // a `TypeSymbol`, so its declaration's kind answers; a built-in interface
    // head with no declaration (`IEnumerable<int>`) is read by name.
    static bool catchArmTypeIsInterface(const TypeRef* rt);

    // §31.2.3 (v0.376): the UNREACHABLE-ARM WARNING — "An arm is unreachable
    // when an earlier, unguarded arm already matches every exception it could
    // match". The coverage relation, the arm-pair walk and the report:
    //
    //   * `checkCatchArmUnreachable` — the warning over every arm pair of one
    //     `try`;
    //   * `catchArmCoveredBy` — is the later ARM covered by the earlier one
    //     (a guarded earlier arm covers nothing; a multi-type alternative is
    //     covered only when every listed type is);
    //   * `catchArmTypeCoveredBy` — is the later TYPE covered by the earlier
    //     one (class/class by derivation, interface/class by conformance,
    //     interface/interface by extension, class/interface only by the bare
    //     `Exception` catch-all);
    //   * `catchArmClassDerivesFrom` / `catchArmClassImplementsInterface` —
    //     the two relations the above are built from;
    //   * `catchArmTypeArgsConvert` — the variance of an interface (§12.9);
    //   * `catchArmTypeIsClass` / `catchArmTypeIsTypeParam` — the two
    //     remaining shape facts.
    void checkCatchArmUnreachable(const ast::TryStmt& trys);
    bool catchArmCoveredBy(const ast::CatchArm& earlier,
                           const ast::CatchArm& later);
    bool catchArmTypeCoveredBy(TypeRef* earlier, TypeRef* later);
    bool catchArmClassDerivesFrom(TypeRef* sub, TypeRef* base);
    bool catchArmClassImplementsInterface(TypeRef* cls, TypeRef* iface);
    bool catchArmTypeArgsConvert(const TypeRef* from, const TypeRef* to,
                                 int depth = 0);
    // fix #8415 (§14.1, §14.2 rule 3, §31.2.3, v0.376): the ancestor chain
    // of a type with each step read at ITS OWN instantiation — the type
    // arguments are part of a generic type's identity, so `B<string>` derives
    // from `A<string>` and NOT from `A<int>`.
    std::vector<std::pair<std::string_view, TypeRef*>>
    catchArmInstantiatedAncestors(TypeRef* ty);
    static bool catchArmTypeIsClass(const TypeRef* rt);
    bool catchArmTypeIsTypeParam(const TypeRef* rt) const;

    // #1621 / §31.2.1 / §20: the simple name of a Named TypeRef — its
    // TypeSymbol's name when declared, else the AST use-site's last
    // qualified-name part (for a built-in with no TypeSymbol, e.g.
    // `IOException`), else `importedName` (a synthetic built-in-ancestor
    // TypeRef minted by `builtinAncestorTypeRef`, which has neither). Empty
    // for a non-Named ref. Shared by `commonTypeOf`'s `convertsInto` and
    // `catchArmNcb`'s ancestor walk so both name a type identically.
    static std::string_view namedRefSimpleName(const TypeRef* ref);
    // fix #5862 (§31.4, v0.338): true for a non-generic, declaration-less Named
    // TypeRef whose simple name is a built-in exception class
    // (`common::isBuiltinExceptionName`) -- `Exception` and its family.
    static bool isBuiltinExceptionRef(const TypeRef* ref);

    // #1621 / §31.2.1: mint a headless Named TypeRef standing for a built-in
    // exception ancestor name reached only through
    // `common::builtinExceptionParentOf` (no AST node names it directly —
    // e.g. `Exception` reached while walking up from `OverflowException`).
    // `declaration` stays null (it IS a built-in) and `importedName` carries
    // the name so `namedRefSimpleName` still reports it correctly.
    TypeRef* builtinAncestorTypeRef(std::string_view name);

    // narrow #7792 (stdlib §2.1 / §7.4, v0.355): the type of a bare
    // `Console.Out` / `Console.Error` in an OPERAND position of `??`, an `if`
    // expression or a `case` expression — `TextWriter`, recorded on the node
    // (the read is otherwise left untyped, #7924). Returns the node's existing
    // type when it has one; null when `e` is null or not a stream read.
    TypeRef* typeConsoleStreamOperand(const ast::Expr* e);

    // §31.4 (v0.240, #2971): the type of `Exception.CauseChain` — a synthetic
    // `Array<ExceptionInfo>` over program-lifetime static astNodes (the pattern
    // `makeConcreteCollectionResult` uses): `Array` so `.Count` and indexing
    // resolve, an `ExceptionInfo` element so `chain[i].TypeName` type-checks.
    // Neither type has a user TypeSymbol.
    //
    // Shared rather than rebuilt: #2971 gave the SAME §31.4 member three more
    // resolution sites (a subclass's own static type, `this.`, `base.`) and a
    // second copy of this builder would be a second place for the element type
    // to drift from the receiver's.
    TypeRef* excCauseChainTypeRef();

    // fix #2337 (stdlib §2.15 Errors, v0.360): the type of a
    // SerializationException fault-location member — `Offset: long?`,
    // `Line: int?`, `Column: int?` — or nullptr for any other member, so every
    // §31.4 resolution site types the three from ONE statement.
    TypeRef* excSerLocationTypeRef(BuiltinExcMember k);

    // fix #9980 (§31.4 / §7.5 rule 2, v0.361): the DECLARED type of a §31.4
    // built-in exception surface member read on a DECLARATION-LESS built-in
    // exception (or `ExceptionInfo`) receiver — the `.` spelling's "#600
    // phase c" block, now ONE helper asked by BOTH spellings, so §7.5 rule 2
    // ("`x?.M` resolves `M` as `x.M` does") holds for the member's TYPE as
    // well as for its existence (fix #9942 gave the two spellings ONE
    // refusal sentence). Null when the member is not on that receiver's
    // surface.
    TypeRef* builtinExcSurfaceMemberType(const TypeRef* recvTy,
                                         std::string_view member);

    // #1621 / §31.2.1: the ancestor-name chain of `ty` (most-specific first,
    // `ty` itself included), walking the TypeSymbol base-type chain, the AST
    // TypeDecl's declared bases (built-in bases have no TypeSymbol and are
    // only visible here), AND — once a walked node is itself a built-in
    // Named type with no further AST bases — the built-in exception
    // hierarchy table (`common::builtinExceptionParentOf`), so a purely
    // built-in ancestor chain (e.g. `OverflowException` ->
    // `ArithmeticException` -> `Exception`) is still discoverable. Bounded:
    // a node is "visited" the first time its name (or, for an unnamed node,
    // its pointer) is seen, and the guard gates the WALK itself, so a §12.10
    // base-type cycle that reaches this walk during error recovery cannot
    // loop forever (#1624 precedent); a hard iteration cap is defense in
    // depth.
    std::vector<std::pair<std::string_view, TypeRef*>> namedAncestorChain(
        TypeRef* ty);

    // #1621 / §31.2.1: does `ty` (or one of its ancestors, per
    // `namedAncestorChain`) carry the simple name `ancestorName`? Used by
    // both `convertsInto` (does `from` subtype/widen into `to`, by name, when
    // one side is a built-in with no TypeSymbol to run `isSubtype` on) and
    // `catchArmNcb`'s Step 2 (does every OTHER listed type also have this
    // candidate ancestor?).
    bool hasNamedAncestor(TypeRef* ty, std::string_view ancestorName);

    // §11 / §12.9 / §5.1 (#1935): does the USER-declared type `from` actually
    // implement (directly or transitively) a BUILTIN interface whose simple name
    // is `builtinBaseName`? Interface conformance in Bezel is nominal — a type
    // conforms only by listing the interface among its bases — so a builtin base
    // absent from `from`'s transitive declared-base closure is PROOF `from` does
    // not conform. A builtin interface base carries a null declaration and is
    // therefore dropped from `baseTypeRefs` (TypeResolution records only bases
    // with a resolved TypeSymbol); it survives only on the SYNTACTIC AST base
    // list, and its own builtin supers (IList<T> → … → IEnumerable<T>) live only
    // in the hardcoded builtin interface hierarchy. This walk consults all three
    // — `baseTypeRefs`, the AST base list, and `builtinInterfaceAncestors` on any
    // builtin node — so a class implementing a more-derived builtin interface
    // still counts as implementing its builtin supers. Used by `checkAssignable`
    // to REJECT a user-declared source assigned to a builtin generic interface it
    // does not implement, instead of `variantGenericAssignable`'s conservative
    // user→builtin residual accept.
    bool userTypeImplementsBuiltinIface(TypeRef* from,
                                        std::string_view builtinBaseName);

    // §22.8 / §23.1 (v0.270, #3299/#3316): per-instance narrowing of the
    // readonly assignable context. The pre-fix code used a bare
    // `if (inConstructor_) return;` (and its `:=` / ref/out / property
    // siblings), letting any constructor body write any other instance's
    // readonly field. §22.8 v0.270: "The context is per-instance, not
    // per-type: an instance readonly field is assignable only through an
    // lvalue chain rooted at `this` — an explicit `this.F := e` or the
    // bare in-scope spelling that resolves to `this`'s storage — so a
    // constructor of the declaring type may NOT write another value's
    // readonly storage held in a parameter, local, or field." Returns
    // true iff the chain rooted at `target`'s base is `this` (explicit
    // or bare-implicit-this). Used by the four construction-window
    // carve-out sites to narrow the instance-readonly carve-out from
    // `inConstructor_` alone to `inConstructor_ && thisRooted`; the
    // static-readonly window is decided by isReadonlyStoreWindowOpen
    // (§22.8, v0.340, #6852), not here.
    // Mirrors PureBodyWalker::targetRootSymbol's chain-walk shape but
    // adds the bare-implicit-this spelling check (FieldSymbol of
    // currentType_) the PureChecker walk does not.
    bool isThisRootedLValueTarget(const ast::Expr& target) const;

    // §22.8 / §23.1 (v0.340, #6852): the single assignable-window predicate
    // for a `readonly` field or auto-property, consulted by every store form
    // (`:=`, compound assignment, `++`/`--`, `ref`/`out` binding). The rule is
    // stated at its definition in ExprTypecheck.cpp.
    bool isReadonlyStoreWindowOpen(const ast::Expr& target,
                                   const TypeSymbol* declaring,
                                   bool isStatic) const;

    // Slice S7: diagnose assignment to a readonly field outside the
    // declaring class's constructor. Tracks only the `this.<field>`
    // target shape; `other.f := X` would need cross-object readonly
    // tracking that we don't have yet (and rarely matters in practice).
    void checkReadonlyAssignment(const ast::AssignmentStmt& as);

    // §17.6/§22.8 (v0.298, #4290): the shared readonly-FIELD write-target
    // check (construction-window carve-out + `readonly` modifier
    // rejection), factored out of `checkReadonlyAssignment` so BOTH
    // AssignmentStmt and IncrementStmt consult ONE implementation instead
    // of IncrementStmt having none at all — the same #2868 shape already
    // used for `checkPropertyWriteTarget`. `incOp` is null for an
    // assignment target and the operator token ("++"/"--") for an
    // increment target.
    void checkReadonlyFieldWriteTarget(const ast::Expr& target,
                                        const SourceLocation& loc,
                                        const char* incOp);

    // §6.6 / A.6 (v0.184, #1690): reject an assignment/increment `target`
    // whose lvalue chain bases on a method-call result — grammar A.6
    // restricts an LValue's base to `Identifier | "this"`, and §6.6 states
    // "A.6's lvalue shape applies unchanged: a method-call result cannot
    // base the chain — extract it to a local first." Shared by
    // AssignmentStmt and IncrementStmt, which both consume grammar A.6's
    // `LValue` production.
    void checkLValueChainNotCallBased(const ast::Expr& target);

    // §23.3 / §23.1 / §13.6 / §17.6 (v0.240, #2868): the shared
    // property-or-indexer WRITE-TARGET check — no setter, a readonly
    // auto-property written outside its assignable context, or a setter that
    // is not accessible here. Called from BOTH statement forms that write
    // through grammar A.6's `LValue`: AssignmentStmt (`x := e`, `x op= e`)
    // and IncrementStmt (`x++` / `x--`). §17.6 states the increment operand
    // rule in the same terms the assignment target obeys — "The operand must
    // be an assignable lvalue (a local variable, a writable field, an indexer
    // slot, or a property with a setter …). Read-only locations cannot be
    // incremented." — so the two share ONE implementation rather than the
    // hand-maintained mirror that was found missing this check twice (#2309,
    // #2868). `incOp` is null for an assignment target and the operator token
    // ("++"/"--") for an increment target; it selects the diagnostic's verb
    // and adds the §17.6 citation, leaving every assignment message
    // byte-identical to what it was before the extraction.
    void checkPropertyWriteTarget(const ast::Expr& target,
                                  const SourceLocation& loc,
                                  const char* incOp);

    // §A.6 `LValue` (v0.338, #6071): an assignment, compound-assignment or
    // `++`/`--` target is `Identifier` or `this` extended only by `.Identifier`
    // and `[ArgList]`; the null-conditional `?.` is not in the production, so
    // a `?.` hop anywhere along the target's chain is a compile error.
    // `incOp` is null for an assignment target, else "++"/"--".
    void checkLValueChainShape(const ast::Expr& target,
                               const SourceLocation& loc,
                               const char* incOp);

    // fix #10760 (§7.4 / §9.4 / §17.8 / §22.3, v0.361): the POSTFIX-`!`
    // chain over a nullable VALUE type — what §17.8's "purely a type-system
    // assertion" makes a VALUE rather than a storage location.
    //
    // §17.8 (v0.361), verbatim: "`x!` … is purely a type-system assertion
    // (with a runtime null check); it does not move, copy, or borrow beyond
    // what reading `x` already does". Reading a LOCAL or PARAMETER of VALUE
    // type yields the VALUE, so `c!` over `c: B1?` is a B1 value and
    // `c!.F` is a COMPONENT OF THAT VALUE — not a storage location. A store
    // through it lands in a temporary and is lost (MEASURED on the base
    // r30-c1 `6eb9781cc`: `Mut(ref c!.F)` compiled, ran, and printed the
    // STALE value `2`).
    //
    // The one chain this does NOT reject is the one that LEAVES the value:
    // §7.4's own key, borrowed from §9.4 ("a chain that hops through a
    // class- or interface-typed member leaves the receiver") — `c!.Owner.Name`
    // names storage in the BORROWED heap object (§9.7) and is admitted.
    struct PostfixBangValueChain {
        // The chain is rooted at a postfix `!` over a LOCAL or PARAMETER of
        // NULLABLE VALUE type.
        bool isValueChain = false;
        // The chain's store lands INSIDE that value (no hop leaves it
        // through a class- or interface-typed member — §9.4's key).
        bool staysInside = false;
        // The chain has at least one `.member` / `[index]` hop above the `!`
        // — the shapes §22.3 / §17.6 speak of.
        bool hasHop = false;
        std::string baseName;    // the local / parameter's name
        std::string typeName;    // the declared type's name (non-nullable)
        std::string memberName;  // the first member hop above the `!`
    };
    PostfixBangValueChain postfixBangValueChain(const ast::Expr& target);

    // fix #10760 (§7.4 / §9.4 / §17.6 / §17.8, v0.361): the STORE-side
    // rejection — a plain store, a compound assignment or an increment
    // through a postfix-`!` chain over a nullable VALUE type. `op` is the
    // store's own operator (":=", "+=", "++", …) and selects the remedy's
    // spelling (§6.6 / §17.6's desugarings).
    void checkPostfixBangValueStore(const ast::Expr& target,
                                    const SourceLocation& loc,
                                    std::string_view op);

    // §22.3 "ref and out argument locations" (v0.184, #1682): validates a
    // bare `ref`/`out` call argument's operand against the section's
    // assignable-storage-location categories — a mutable local variable, a
    // writable field, an indexer slot, or a property with an accessible
    // setter — and its declarative exclusions: no `using var` binding, no
    // readonly field/property outside its assignable context (§22.8/§23.1),
    // and no mutable static admitted only in the two forms of §22.12 rule 2.
    // The section's remaining exclusion — no location of OWNED state (an
    // owned local/parameter, an owned field, an owning-collection/owning-
    // inline-array slot) — is dataflow-dependent (whether a plain local
    // currently holds an owned value) and is checked separately by the
    // ownership pass (MethodOwnership::checkRefOutOwnedOperand), which
    // tracks live ownership state; this function only covers the
    // declaration-based categories. A no-op for every call-argument
    // modifier except the two BARE pre-declared forms "ref" and "out" —
    // "out var"/"out using var"/"out owned var" always declare a FRESH
    // local (no pre-existing-location question), and "owned"/"scoped" are
    // unrelated call-site markers (§22.3 / §28.14). `calleeName` is the
    // called member's own name ("" when it has none), used by the #10760
    // diagnostic to name the copy-out spelling §7.4 asks for.
    void checkRefOutOperandCategory(const ast::CallArgument& a,
                                    std::string_view formalParamModifier = "",
                                    std::string_view calleeName = "");
    // Shared by the Identifier and MemberAccess cases of
    // checkRefOutOperandCategory: readonly-outside-context (§22.8) and
    // mutable-static-rule-2 (§22.12) for a field operand.
    FieldSymbol* readonlyInlineArrayElementOutsideWindow(
        const ast::Expr& target);
    void checkRefOutFieldOperand(FieldSymbol& fs, const ast::Expr& target,
                                 const char* kind);
    // §9.4 (v0.236 / v0.307 "Value receivers are borrows"): in a record
    // method body (not ctor, not static), reject any store that would land
    // in the receiver's own storage — `this.F := e`, bare `F := e`, the
    // same chain passed as `ref`/`out`, and `++`/`--` over the same shape.
    // Called from checkReadonlyAssignment (every AssignOp), from
    // checkRefOutOperandCategory (ref/out arguments), and from the
    // IncrementStmt site. Returns true if a diagnostic was reported.
    bool checkRecordReceiverStore(const ast::Expr& target,
                                  std::string_view op,
                                  const SourceLocation& loc);

    // fix s12_7_0002 / s12_7_0003 (§12.7, v0.307): true iff `sym` (a local
    // or parameter) is CURRENTLY §12.7-narrowed (`narrowings_`), its
    // DECLARED type is the box-holding `Object`/interface location
    // (mirrors `narrowFromTypeTest`'s own `isBoxHoldingLocation` lambda so
    // the two agree by construction), and the narrowed type is a VALUE
    // type — i.e. narrowing put a §8.6 box in play, as opposed to an
    // ordinary reference-type narrowing, which §12.7 states is unaffected
    // ("Narrowing to a *reference* type is unaffected: no box is
    // involved, and writes through the narrowed binding are ordinary
    // reference-type writes").
    bool narrowedToBoxedValue(Symbol* sym);

    // fix s12_7_0002 / s12_7_0003 (§12.7, v0.307): §12.7's box-write rule,
    // positions (i) (assignment/compound-assignment/++/--) and (ii) (a
    // `ref`/`out` argument) — "A write whose store would land in the box
    // is a compile error ... an lvalue chain (grammar A.6 `LValue`)
    // extending the binding with a `.` or `[...]` hop." Walks `target`
    // exactly as `checkLValueChainNotCallBased` does (peeling
    // `.member`/`[index]`/postfix-`!` hops down to the chain's base) and,
    // when the base is a §12.7-narrowed-to-a-boxed-value binding AND at
    // least one `.`/`[...]` hop was peeled, reports the box-write error
    // and returns true. A hop count of zero (a bare `o := …` / `ref o`)
    // is the admitted bare-binding form and is left untouched — position
    // (i)'s bare-binding carve-out is `checkReadonlyAssignment`'s own
    // business, and (ii) never passes a bare identifier through this
    // function's hop gate in the first place.
    bool checkNarrowedBoxWrite(const ast::Expr& target, std::string_view verb,
                               const SourceLocation& loc);

    // Shared by the MemberAccess and Index cases of
    // checkRefOutOperandCategory: no-setter / readonly-auto-outside-context /
    // setter-visibility for a property (incl. indexer) operand — mirrors the
    // §23.1/§23.3/§13.6 assignment-target checks inline in visitStmt.
    void checkRefOutPropertyOperand(PropertySymbol& ps, const ast::Expr& target,
                                    const char* kind);

    // Slice S5: member lookup that walks the base-type chain.
    // BFS over the inheritance graph (no cycle detection — the spec
    // forbids cycles; sema's class-graph validation slice will catch
    // them). First match wins; ambiguity resolution between sibling
    // interfaces is a separate slice.
    Symbol* lookupMember(TypeSymbol* type, std::string_view name) const;

    // §2.7 (v0.315): is `name` an accessible INSTANCE member of the current
    // enclosing type (its own or an inherited one) reached from a STATIC body?
    //
    // This is the §2.7 *Through nesting* rule the compiler already ENFORCES:
    // `lookupName` returns nullptr for exactly this case (see its two
    // `inStaticMember_` filters), which is what turns the bare name into a
    // compile error. The predicate exists so the diagnostic can NAME that case
    // instead of reporting the name as undefined — the name is not undefined,
    // it is an instance member a static body has no `this` to reach it through.
    //
    // §22.10 (v0.315) primary-constructor parameters are EXCLUDED: a capture
    // field is not a member (§22.10's own words), so a bare `count` in a static
    // body is a §22.10 rejection and keeps its existing wording. Only plain
    // instance FIELDS are in scope here — the static-context filter in
    // `lookupName` never declines an instance method or property (they resolve
    // and are diagnosed elsewhere), so widening this to them would change a
    // verdict this lane must not change.
    bool isStaticCtxInstanceMemberOfEnclosingType(
        std::string_view name) const;

    // fix #8041 / #8043 (§8.1 / §26.5 / §22.12, v0.350): the root `Object`'s
    // CLOSED surface, checked at the CALL: a call whose arity matches no
    // declared form of one of §8.1's five members is refused (the arity
    // axis #7973's by-name closure left open), and the one STATIC member
    // (`ReferenceEquals`) is refused when it is spelled through an INSTANCE.
    // The canonical site is `typeCall`'s #2446 universal-arity block
    // (src/sema/ExprTypecheck_Calls.cpp), which is outside this lane's
    // budget and skips every PRIMITIVE-typed receiver — the root `Object`
    // is one. The check's own comment (at its definition in
    // src/sema/ExprTypecheck.cpp) states the rationale; its only entry
    // point is `recordImportedMethodDefaultObligation`, this lane's one
    // per-call hook.
    void checkObjectClosedSurfaceCall(const ast::CallExpr& ce);

    // §26.5: extension-member lookup. Consulted ONLY when no instance member
    // matches (instance members win — an extension never shadows a real
    // member). Searches the module's ExtensionSymbols for one whose target
    // type equals `receiver` (or one of its ancestor types, per §26.5 step 2)
    // and that declares a member named `name`; returns that MemberSymbol, or
    // null. `receiver` is the receiver's resolved TypeRef (its nullability is
    // ignored — §26.2 forbids `extension int?`).
    // §26.5 (#714): when a generic-extension method is found (extension has
    // free type variables), the inferred binding (e.g. T → int) is written into
    // `outBinding` so the caller can record it for typeCall and codegen.
    // §26.5.1 rule 1 / §26.5 rule 4 (#1307): when more than one candidate
    // block is applicable (matches `receiver` and declares `name`), the
    // candidates are ranked by subtype specificity on their receiver-
    // substituted heads; a unique most-specific candidate wins, and a tie
    // among two or more equally-specific candidates is a compile error naming
    // each one (defining module, declared head incl. `where` clause,
    // declaration site) — `loc` is the diagnostic's location (the call site)
    // and `reportAmbiguity` lets a pure existence PROBE (see
    // extensionNameBlockedNote) suppress the diagnostic, since a probe must
    // not itself cause the ambiguity error it is only checking for.
    // fix #2328 (§26.5, v0.236): `arity` (default -1 = no filter) narrows
    // the candidate set to extension members whose parameter list has exactly
    // that many parameters — the per-call arity check the §26.5 step-2 lookup
    // previously skipped. A non-negative `arity` does NOT change the
    // specificity ranking: an arity-filtered ambiguity still raises rule 4,
    // and an arity-filtered unique winner is still preferred over an
    // arity-mismatched block. Bare-reference call sites (which have no
    // arity — they produce a Function value) leave it at the default.
    //
    // Parameter order is preserved with the original (receiver, name, outBinding,
    // loc, reportAmbiguity) signature plus the new `arity` at the END, so the
    // existing call sites — which pass `nullptr` for outBinding at the third
    // slot — keep working without edits. The new arity-filtered path used by
    // the §26.5 call-site fix in ExprTypecheck_Calls.cpp passes both an arity
    // AND a non-null outBinding.
    //
    // fix #10508 (§8.1 / §26.5 rule 1, v0.361): `reportClosedSurface` (the
    // LAST parameter, default true) gates the §8.1 CLOSED-SURFACE refusal
    // alone — the "no member `X` on type `Object`" diagnostic the no-match
    // branch draws. That refusal is a MEMBER-RESOLUTION refusal: it answers
    // "does the receiver `Object` have a member `X`?", and it is drawn by the
    // `.` / `?.` spellings. A BARE-NAME lookup (§2.7 rule 1) asks a different
    // question — "which declaration of this name is in scope?" — and the
    // extension arm is only ONE of its candidate sources, so the refusal is
    // over-broad there: the name may be a local, a parameter, a module
    // declaration, or a declared-result case (§35.3), none of which the
    // receiver's closed surface decides. The bare-name caller
    // (`lookupExtensionSelfMember`) therefore passes false: a name the §26.5
    // search does not answer is SILENT there, and the lookup falls through to
    // the later §2.7 rules unchanged. The §26.5.1 AMBIGUITY diagnostic is
    // NOT gated by this flag — a real ambiguity between two extension members
    // is a fact about the name, not about the receiver's surface, and it is
    // reported from the bare-name path too.
    Symbol* lookupExtensionMember(
        const TypeRef* receiver,
        std::string_view name,
        std::vector<std::pair<std::string, TypeRef*>>* outBinding = nullptr,
        SourceLocation loc = SourceLocation{},
        bool reportAmbiguity = true,
        std::ptrdiff_t arity = -1,
        bool* outAmbiguous = nullptr,
        bool reportClosedSurface = true);
    // fix #8205 (§26.5 rule 4, §27.6, v0.355): `outAmbiguous`, when given, is
    // set to whether the lookup reached the rule-4 tie (two or more equally
    // specific blocks) — the silent `reportAmbiguity=false` probe otherwise
    // returns the tie's error-recovery fallback indistinguishably from a
    // unique winner, which is how a method reference over a split overload
    // set bound by DECLARATION ORDER.

    // §26.5 step 1 (v0.183): when an instance member of `name` name-blocks
    // extension lookup for `receiver` and the committed instance call then
    // fails (no applicable overload, wrong arity, or inaccessible), the
    // spec requires the diagnostic to "note a same-named extension where
    // one exists" — a name-blocked extension was never even considered, so
    // without this note a caller cannot tell their extension was shadowed
    // rather than simply not found. Returns an empty string when no
    // same-named extension matches `receiver` (append nothing), else a
    // clause of the form "; note: ..." ready to append to a diagnostic
    // message.
    std::string extensionNameBlockedNote(const TypeRef* receiver,
                                         std::string_view name);

    // fix #6814 / narrow #6784 / #6805 (language spec §27.6, §26.5, v0.340):
    // the diagnostic for a BARE (non-call) reference `e.<name>` /
    // `e?.<name>` to a stdlib §5 operator that `receiver` dispatches
    // structurally (no method symbol), or "" when no rejection applies —
    // including when a user extension member named `name` applies to
    // `receiver` (§26.5 rules 2-3: that extension is what the reference
    // resolves to, §27.6 admits extension-method references). The one
    // decision every bare-operator arm (string `.`, the interface table `.`,
    // and the `?.` table) reads.
    std::string bareStructuralOperatorReject(const TypeRef* receiver,
                                             std::string_view name,
                                             bool nullCond,
                                             SourceLocation loc);

    // §26.1 / §26.5: bind a resolved extension member to the member-access
    // expression — set its exprSymbol and the access's exprType. For a method
    // this is the §27.6 method-reference function type (the CallExpr handler
    // reads the MethodSymbol's decl for a call's return type); for a computed
    // property it is the property's declared type.
    void resolveExtensionMember(const ast::MemberAccessExpr& ma,
                                Symbol* member);

    // §2.7 rule 1 (#2097): resolve a bare name. When `memberBeforeModuleType`
    // is set, an accessible instance member of the enclosing type outranks a
    // same-named MODULE-level declaration (a top-level type) — the implicit-
    // `this.member` reading, used only in VALUE position; locals/params still
    // shadow the member. The default (false) keeps the historical order
    // (lexical scopes, incl. module, then the enclosing-type member as a
    // fallback), which the member-access-HEAD and pattern callers rely on so a
    // dotted head like `Color.Red` / `Data.M()` still resolves its head to the
    // top-level type.
    //
    // fix #9369 (§8.1 / §2.7 *Enclosing-type members*, v0.359):
    // `rootObjectSurface` adds the root `Object`'s universal INSTANCE members
    // (`ToString`, `GetHashCode`, `Equals`, `GetType`) to the enclosing-type
    // rank — they are INHERITED members of every class (§8.1), and §2.7 admits
    // the enclosing type's accessible members, "inherited included", to rule 1's
    // bare-name lookup. The caller sets it only for the BARE CALLEE position
    // (§2.7's table: "Bare callee ... between local scope and module
    // declarations"), so the method-GROUP reading of the same name (a bare
    // value read, §27.6) is untouched: forming a function value over the root's
    // universal members needs a bound thunk the compiler has no lowering for,
    // and that is a separate question from the CALL this arm admits.
    //
    // fix #10508 (§26.1 / §2.7 *Enclosing-type members* / §26.5, v0.361): the
    // `node` parameter carries the expression the name was read at, so the
    // EXTENSION arm below can record the §26.5 free-variable binding on it
    // (the same record `resolveMemberAccess` makes on the member-access node)
    // and report at the name's own position. Null at the call sites that only
    // ask "does this name resolve?".
    Symbol* lookupName(std::string_view name,
                       bool memberBeforeModuleType = false,
                       bool rootObjectSurface = false,
                       const ast::Expr* node = nullptr);

    // fix #10508 (§26.1 / §2.7 *Enclosing-type members* / §26.5 rule 1 and
    // rule 2 / §26.5.1, v0.361): inside an `extension` block, the block's OWN
    // members — and the other blocks over the same head — answer a BARE name
    // exactly as the `this.`-qualified spelling answers it.
    //
    // §26.1 (v0.361): "Inside the block, methods and computed properties are
    // written as if they were instance members. `this` refers to the
    // receiver." §2.7 (v0.361) rule 1's *Enclosing-type members* puts a
    // type's own accessible members into rule 1's bare-name lookup at the
    // bare-value-read and bare-callee positions ("between local scope and
    // module declarations"), and §26.1 writes the block's members as instance
    // members — so the block's own members are in scope for each other by
    // their bare names, exactly as a class's own members are.
    //
    // The candidate set is the §26.5 one, asked with the SAME receiver the
    // `this.M` spelling asks with (the block's own declared head), so the
    // bare spelling and the qualified spelling agree on the member, on the
    // overload set (§22.6) and on the §26.5.1 ranking. The extended type's
    // OWN member of that name is found by the enclosing-type arm of
    // `lookupName` and wins — §26.5 rule 1 ("If `x`'s declared type (or any
    // base type) *declares* any instance member named `Foo` ... instance
    // resolution is committed and extension blocks are **never consulted**
    // for that name on that receiver") — which is what `this.M` does too.
    //
    // `arity` is the call's arity (-1 outside a call context — the §27.6
    // bare-reference case), `loc` the name's position, and `node` the
    // expression the name is read at (the §26.5 free-variable binding is
    // recorded on it).
    Symbol* lookupExtensionSelfMember(std::string_view name,
                                       SourceLocation loc,
                                       std::ptrdiff_t arity,
                                       const ast::Expr* node);

    // §16.4 / §19.6 (issue #738): per-`case` pattern legality checks shared by
    // the expression and statement case forms — reject `step` in a range
    // pattern (stride has no membership meaning, §16.4) and an unguarded `_`
    // catch-all in a non-last arm (§19.6). Both are clean diagnostics that
    // replace a downstream codegen IR failure / silently-unreachable arms.
    // §16.6 (#6928): `scrutTy` is the scrutinee's recorded type (null when
    // unknown); the reversed-bounds verdict reads the bounds as values of it.
    void validateCaseArms(const std::vector<ast::CaseArm>& arms,
                          const TypeRef* scrutTy);

    // fix #10756 (§19.3, §5.1, §7.4, §22.6, v0.361): a COMPARING PATTERN's
    // OPERAND — a range pattern's bound (`0..n`) or a relational pattern's
    // operand (`> n`) — is READ AT THE SCRUTINEE'S TYPE (§19.3), so it must
    // CONVERT to that type under §5.1. §19.3, verbatim: "each written bound
    // converts to the scrutinee's type under §5.1 (a constant by its value,
    // and a bound that does not is a compile error at the pattern — a pattern
    // has no fallback to the bounds' own type, since it converts its scrutinee
    // to nothing)".
    //
    // §5.1 lifts an implicit conversion to the NULLABLE forms only ("`S?`
    // implicitly converts to `T?` whenever `S` implicitly converts to `T`"), so
    // `int?` NEVER converts to `int`: an operand that is still NULLABLE is a
    // compile error AT THE PATTERN. A §7.4-NARROWED read IS of its
    // non-nullable type at that position (§22.6: "a read of a binding §7.4 has
    // narrowed non-null is of its non-nullable type"), so a narrowed `int?`
    // operand CONVERTS and is admitted — and it must be PUBLISHED, so codegen's
    // shared #6674 unwrap extracts the payload of the `{i8 hasValue; T}`
    // carrier the read still loads.
    //
    // Called from BOTH `case` handlers (the CaseExpr arm in
    // ExprTypecheck_Exprs.cpp and the CaseStmt arm in ExprTypecheck.cpp) after
    // the arm's operands have been VISITED (so each operand carries a recorded
    // type). Two call sites, one implementation, so the two spellings of
    // `case` cannot drift.
    void checkComparingPatternOperands(const ast::Pattern* pat);

    // ── §19.3 (v0.334, #5870) *Move-only payload bindings across a write
    // point* ──────────────────────────────────────────────────────────────────
    //
    // "Such a binding may therefore not be live at a write point of the
    // construct, unless the scrutinee's source is provably unwritten during
    // the construct." The rule spans §15.3's restatement (:2891) and §9.4's
    // *Move-only receivers* (:1407), which routes two shapes into it — a `this`
    // that addresses payload bytes, and a binding used as a receiver.
    //
    // ONE checker, called from BOTH `case` handlers (CaseStmt in
    // ExprTypecheck.cpp, CaseExpr in ExprTypecheck_Exprs.cpp) at the same
    // point in each — after every arm has been visited, so every binding has
    // been registered and every arm body typed. Two call sites, one
    // implementation, so the two spellings cannot drift.
    void checkMoveOnlyPayloadBindingWritePoints(
        const ast::Expr* scrutinee, const std::vector<ast::CaseArm>& arms);

    // §19.3's "provably unwritten" whitelist (:4046/:4053), asked of the
    // scrutinee's SOURCE: a stable local of the body over the construct
    // (§7.4), storage inside such a local's value reached without leaving the
    // value, a `readonly` field outside its construction window, or a
    // borrowing-match binding over one of those. `this`, any other field, an
    // element, a static and a property/indexer read are NOT such a source.
    bool caseSourceProvablyUnwritten(const ast::Expr* scrutinee,
                                     unsigned depth) const;

    // §7.4 *Stable locals* over the whole construct (the region §19.3 names):
    // a local or parameter of the body that is not written, not named by a
    // `ref`/`out` argument, not a `ref`/`out` parameter, and not mutably
    // captured — all three predicates read the per-construct sets the walker
    // fills.
    //
    // §7.4's definition covers "a local variable OR PARAMETER of that body",
    // and a `case` scrutinee is very often a formal — so this takes the
    // `Symbol*` a name resolves to, not a `LocalSymbol*`. Taking the narrower
    // type made every parameter-sourced construct take the reject-by-default
    // branch, which is a silent denial of valid programs (MEASURED: `case p of
    // var a => …` over a `[2 owned]Cell` parameter, with an unrelated write in
    // the arm, was rejected on this tree).
    bool caseLocalIsStableSource(const Symbol* sym,
                                 const std::unordered_set<const Symbol*>&
                                     written,
                                 const std::unordered_set<const Symbol*>& refOut,
                                 const std::unordered_set<const Symbol*>&
                                     captured) const;

    // The evaluation-order event log §19.3's write-point and liveness rules
    // are decided on. `isWrite` false marks a USE of a pattern binding (K5.5
    // "some later use"); `isWrite` true marks a write point, carrying the
    // `what` the diagnostic names.
    struct CaseWritePointEvent {
        bool isWrite = false;
        SourceLocation loc{};
        std::string what;
        const LocalSymbol* bind = nullptr;   // USE only
        std::string bindName;
        SourceLocation bindLoc{};
        // A USE that §19.3 makes live ACROSS its enclosing call — a receiver,
        // an operator / `Equals(T)` operand, or the operand of a
        // compiler-provided inline-array operation — carries the call node, so
        // a write point lexically INSIDE that call still counts against it.
        const ast::Expr* liveAcrossCall = nullptr;
        // Index of this event's enclosing call in `events`, or -1. Only the
        // innermost is recorded; the outer calls' spans are recovered from the
        // event log itself (`callSpanBegin` / `callSpanEnd` are the bounds of
        // the contiguous run of events each call contributed).
        int enclosingCallDepth = -1;
        // Which arm's region this event is in. §19.3: "Each arm's case test
        // reads the source as it stands when that arm is tried (§19.4), so a
        // write point in a declined arm's guard is not a write point for a
        // later arm's bindings." The arms are mutually exclusive, so the write
        // points that can invalidate a binding are its OWN arm's — the guard
        // runs after that arm's test made the binding, and a LATER arm's
        // binding is made after the declined arm's guard already ran.
        int armIndex = -1;
    };

    // Per-construct analysis state, reset at the entry of every construct
    // `checkMoveOnlyPayloadBindingWritePoints` examines. `wpArmIndex_` is the
    // arm whose region the walk is currently inside, and is -1 outside any arm.
    std::vector<CaseWritePointEvent> wpEvents_;
    int wpArmIndex_ = -1;
    std::unordered_set<const Symbol*> wpWritten_;
    std::unordered_set<const Symbol*> wpRefOut_;
    std::unordered_set<const Symbol*> wpCaptured_;
    // Pattern-binding anchor (a `BindingPattern` node or a `PositionalPattern`
    // naked anchor) -> the scrutinee expression of the construct that
    // introduced it. Filled at the TOP of each `case` handler, before the arms
    // are visited, so a NESTED construct's check — which runs while the
    // enclosing one is still mid-walk — can resolve an outer binding's own
    // source (§19.3's last whitelist case).
    std::unordered_map<const ast::Node*, const ast::Expr*> caseBindingSource_;

    void wpWalkStmts(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void wpWalkStmt(const ast::Stmt* s);
    // `receiverOf` is non-null when this occurrence sits in RECEIVER position
    // of that call, which §19.3 makes live ACROSS the call's activation.
    void wpWalkExpr(const ast::Expr* e, int callDepth,
                    const ast::Expr* receiverOf);
    void wpWalkCaseArms(const std::vector<ast::CaseArm>& arms);
    // Every pattern-binding anchor reachable from `p` — the `BindingPattern`
    // nodes and the `PositionalPattern` naked anchors `LocalSymbol::decl`
    // points at for a case binding.
    static void wpCollectBindingAnchors(
        const ast::Pattern* p,
        std::vector<const ast::Node*>& out);
    // Record the WRITE POINT / USE events for one arm's guard and body, with
    // the arm's move-only binding set.
    void wpWalkArmRegion(const ast::CaseArm& arm,
                         const std::vector<const ast::Node*>& anchors,
                         int armIndex);
    // Is `sym` one of this construct's MOVE-ONLY pattern bindings? The kind is
    // read at the substitution (§3.6 rule 2) — `isMoveOnlyValueType` is
    // per-instantiation — so this answers from `LocalSymbol::declType`, which
    // the arm-binding handler already substituted.
    bool wpIsMoveOnlyCaseBinding(const Symbol* sym,
                                 const std::vector<const ast::Node*>& anchors);

    // §19.3 (v0.167, #1371): every member of a `|` pattern-alternative list must
    // resolve to a CONSTANT — a type member is a compile error "in any
    // position", at arm level or inside a positional destructuring slot.
    // `checkAltMembersConstant` walks a pattern (recursing through
    // DestructuringPattern slots and, per §19.3 v0.183 / #1584, AltPattern
    // members) and reports a member that names a type; `altMemberNamesType`
    // resolves whether one member expression denotes a type, `altPartsNameType`
    // the shared dotted-name resolution over an already-split QualifiedName.
    void checkAltMembersConstant(const ast::Pattern* p);
    bool altMemberNamesType(const ast::Expr* c);
    bool altPartsNameType(const std::vector<std::string_view>& parts);

    // §27.8 (v0.294; fix #4050/#4051): resolve a `TypeAliasSymbol` through to
    // the TypeSymbol its `aliasedType` names (a class/record/interface/enum).
    // The ONE fact this family of "does this WRITTEN NAME denote a type"
    // classification predicates needs, and — per the #4038/#4048/#4050/#4051
    // review chain — the shared seam those sites should all resolve through
    // rather than each hand-rolling the same three-line lookup (LANE_RULES
    // §6's "duplicated classification predicate" hazard: fix #4038's
    // `resolveMemberAccess` arm and fix #4048's `altPartsNameType` lambda are
    // two independent copies already; this is written once here and reused
    // by both of THIS commit's fixes rather than becoming a third and fourth
    // copy). `aliasSym->decl`'s `aliasedType` was already eagerly resolved by
    // `Resolver::resolveTopDecl` when the `type` declaration itself was
    // processed (TypeResolution.cpp) — the same fact fix #578's type-position
    // alias transparency also reuses.
    //
    // Returns null when: the alias is somehow declaration-less (should not
    // happen for a module-internal alias, §27.8 — defensive only); the
    // aliased type is not `TypeRef::Kind::Named` (a primitive, function
    // type, or bare generic-parameter target — none of those are the
    // TypeSymbol-based "type" this family recognizes); OR — #4047 — the
    // alias's `aliasedType` has not yet been resolved because it is declared
    // TEXTUALLY BEFORE the (possibly further-aliased) type it names, and
    // `Resolver::resolveTopDecl`'s single forward pass over `src.topDecls`
    // has not reached it yet. Callers inherit that same known-open ordering
    // gap; #4047 tracks it, not this helper.
    TypeSymbol* resolveAliasToTypeSymbol(TypeAliasSymbol* aliasSym);

    // §31.1 (issue #739; v0.243 / proposal 0080 / #3046): the operand of `throw`
    // must be an exception — an instance of `Exception` or a class deriving from
    // it. A primitive/string/record/enum/function thrown value also miscompiles
    // (codegen treats it as an exception-object pointer → SIGSEGV); reject every
    // non-`Exception`-family operand with a clean diagnostic naming the
    // requirement and the remedy. No-op when the value's type is not yet
    // resolved.
    void checkThrowableType(const ast::Expr& value);

    // §31.2.1 (v0.243, proposal 0080, #3046): every CLASS type named in a catch
    // arm pattern must be `Exception` or a class deriving from it — any other
    // class type is provably dead (single inheritance + every throwable is
    // `Exception`-derived), and `Object` is rejected for the opposite reason
    // (universally matching; the catch-all's spelling is the bare `Exception`
    // arm). An INTERFACE-typed arm stays admissible. A generic type parameter
    // used as an arm type must carry an `Exception`-derived class bound.
    // `fallback` anchors the diagnostic when the arm type's own span is the
    // degenerate 0:0 every `ast::Type` carries (Parser::parseType sets none).
    void checkCatchArmType(const ast::Type& armTy, SourceLocation fallback);

    // §31.1 / §31.2.1 / §31.4 (v0.243, #3046): the ONE `Exception`-family
    // predicate — a positive list over `common::isBuiltinExceptionName` (the
    // built-ins, which carry no TypeSymbol) and `sema::builtinExceptionBaseOf`
    // (the class-ancestor walk that works for local AND imported classes,
    // #2950). Shared by the throw-operand rule, the arm-type rule, and the
    // generic-bound rule so all three answer identically.
    bool isExceptionDerivedClass(const TypeRef* ty);

    // §14.2 / §31.2.1 (v0.243, #3046): is `name` a generic type parameter of the
    // enclosing method, type, or extension? Only such a declaration-less Named
    // ref is subject to the arm-type generic-bound rule (every user class,
    // local or imported, carries a TypeSymbol).
    bool isEnclosingTypeParamName(std::string_view name) const;

    // §14.2 / §31.2.1 (v0.243, #3046): does the enclosing declaration's
    // constraint set bound `paramName` by an `Exception`-derived CLASS —
    // directly or through a `where T: U` chain? Decided from the declaration
    // alone, never from an instantiation, exactly as §31.2.1 requires.
    bool typeParamHasExceptionBound(std::string_view paramName);

    // #6757 (§3.6 rule 2 / §14.2, the #5449 ruling): the built-in exception
    // base (§31.4) that a class bound of `paramName` reaches — the built-in
    // itself, a user class deriving from one, or a `where T: U` chain ending in
    // one — or "" when none does.
    std::string_view typeParamBuiltinExceptionBase(std::string_view paramName);

    // fix #8552-ff1 (§14.2 / §3.6 rule 2 / §5.1 / §31.4, v0.361): is `ty` a
    // bare generic type parameter whose CLASS BOUND reaches an
    // `Exception`-derived class? This is the `throw` operand rule's own
    // `exceptionBoundParam` predicate (`checkThrowableType`), read here so the
    // two sites cannot drift: a type parameter is a declaration-less Named ref
    // whose name is a type parameter of the enclosing declaration, and
    // `typeParamBuiltinExceptionBase` walks the bound chain (`where TEx:
    // Exception`, `where TEx: U`, a user class deriving from a built-in
    // exception).
    bool builtinExceptionBoundTypeParam(const TypeRef* ty);

    // stdlib §2.14 / §2.15 (v0.360, #9511 / #2349): does the enclosing
    // declaration's constraint set bound `paramName` by the DECLARATION-LESS
    // built-in interface `iface` (`ISerializable`, `IDeserializable`) —
    // directly, through a declared type that declares it, or through a
    // `where T: U` chain (§14.2)? `forEachConstraintBound` yields only bounds
    // that carry a declaration, so the built-in is found here by name.
    bool typeParamHasBuiltinInterfaceBound(std::string_view paramName,
                                           std::string_view iface);

    // The one built-in interface that bounds the type parameter `recv` (§14.2)
    // or that the interface `recv` extends (§11.2, v0.376) and that declares
    // `member` as a member that objects answer from their itmap
    // (`BuiltinIfaceMember::inItmap`). Null when there is none or more than one.
    TypeRef* builtinFaceOf(const TypeRef& recv, std::string_view member);

    // `ma` is `x.M`, `recv` the type of `x`, and no declared type has `M`. If
    // `ma` is the callee of the current call and `builtinFaceOf` finds the
    // interface of `M`, records it as `sema::builtinFace(ma)` and returns true.
    // Only the call `x.M(..)` is lowered so: `x?.M(..)` and the method
    // reference `x.M` stay refused.
    bool bindBuiltinFace(const ast::MemberAccessExpr& ma, const TypeRef& recv);

    // The syntax node of the built-in type `name`, as an annotation would make
    // it. `name` must have static storage.
    static const ast::Type* builtinTypeNode(std::string_view name);

    // Checks and types the call `ce` of `member`, read at the built-in
    // interface `face` (`sema::builtinFace`), by the member's row (§22.5,
    // §14.2). The handler of an event is checked where every event handler is
    // (`plainEventHandlerSlot`).
    void typeBuiltinFaceCall(const ast::CallExpr& ce, const TypeRef& face,
                             std::string_view member);

    // §5.1 (issue #738): fold `e` to a compile-time integer constant, resolving
    // `const` identifiers through the typecheck scope. Used to decide whether an
    // int initializer/value may implicitly narrow to a narrower integer target
    // (a literal/arithmetic/const may; a variable or call result may not).
    std::optional<long long> foldIntConstExprTC(const ast::Expr& e);

    // fix #6869 / #6913 / #6915 (§17.14 "Evaluation", §6.1, v0.340): the TYPED
    // evaluation of an integer constant expression. §17.14: "A constant
    // expression is evaluated at compile time under the same semantics the
    // expression has at run time -- §6.1 checked integer arithmetic", and an
    // evaluation fault "is a compile error at the constant expression, never a
    // deferred runtime fault". foldIntConstExprTC is untyped (unchecked
    // `long long`, ulong above LLONG_MAX declined), so it cannot see that
    // `-C` with `C: uint` or `1U - 2U` has no `uint` result.
    //
    // `constIntValueTC(e)` is the exact value of `e` (each node read at the
    // static type sema recorded for it, which is the type the run-time
    // operation has) when `e` is an integer constant expression whose
    // evaluation does not fault; nullopt otherwise (not constant, not
    // integer-typed, or faulting). `checkConstEvalFault(e)` runs once per
    // unary/binary node after it is typed and reports the node's own fault
    // (operands that already faulted are not re-reported; the node is marked
    // faulted instead, `constFaulted_`).
    std::optional<__int128> constIntValueTC(const ast::Expr& e, int depth = 0);
    void checkConstEvalFault(const ast::Expr& e);
    std::unordered_set<const ast::Expr*> constFaulted_;
    // §17.14 (v0.340): "§20's and the boolean operators' short-circuiting (an
    // operand that would not be evaluated at run time is not evaluated at
    // compile time and contributes no fault)". >0 while visiting an operand a
    // constant has decided is not evaluated: the right operand of `and` whose
    // left is the constant `false` (of `or`: `true`), the `then` branch of an
    // `(if c …)` whose condition is the constant `false`, the `else` branch
    // when it is `true`. Every §17.14 evaluation-fault report consults it.
    int constDeadOperandDepth_ = 0;
    // fix #6915 (§17.14, v0.340): const-initializer roots whose declaration's
    // own range check reports their overflow (no second report), mapped to
    // the written integer type (nullopt: inferred, i.e. the root's own type).
    std::unordered_map<const ast::Expr*, std::optional<PrimitiveType>>
        constInitRoots_;
    // The nesting of operators and of constants that name one another at which
    // the typed folds give up; it also ends a cyclic initializer, which is
    // rejected on its own (checkConstInitCycles).
    static constexpr int kMaxConstantDepth = 1000;
    // The value of a `bool` constant expression (literal, `not`, `and`/`or`,
    // a comparison, a `bool` const reference, an `(if …)`), or nullopt. Decides
    // the dead operands above.
    std::optional<bool> foldBoolConstTC(const ast::Expr& e, int depth = 0);
    // fix #11445 (§17.14 / §20, v0.377): the `if` expression's condition
    // decision, handed to the SHARED folder (`sema::foldIntConst`,
    // `sema::containsConstDivByZero`). The typed folder decides it — one
    // rule, one decision — and the shared folder asks, so the branch a
    // `const` folds to and the branch the shared fault probe reports are
    // the SAME branch (§20: "only the selected branch is evaluated"). The
    // shared folder never decides the condition itself; a caller with no
    // typed folder passes no decider and the shared folder keeps its
    // historical behaviour.
    ConstIfDecider ifDecider() {
        return [this](const ast::Expr& e, int depth) {
            return foldBoolConstTC(e, depth);
        };
    }
    // The type of a reference to a named constant, as the shared folder asks for
    // it: the recorded type of the node, or nullopt.
    ConstRefTypeResolver constRefType() {
        return [this](const ast::Expr& ref) -> std::optional<PrimitiveType> {
            const TypeRef* t = ctx_.exprType(ref);
            if (!t || t->kind != TypeRef::Kind::Primitive || t->nullable)
                return std::nullopt;
            return t->primitive;
        };
    }
    // The parts of constantValueTC that the typed folds share: the `char` and
    // `string` forms, a comparison of any two constants, and a reference to a
    // `const` — local, member, qualified or imported — whose value is converted
    // to the type of the reference.
    std::optional<ImportedConstant> foldTextConstTC(const ast::Expr& e,
                                                    int depth);
    std::optional<bool> foldComparisonTC(const ast::BinaryExpr& e, int depth);
    std::optional<ImportedConstant> referencedConstantTC(const ast::Expr& e,
                                                         int depth);
    // The `const` that `e` names, or another symbol or null.
    Symbol* constSymbolOf(const ast::Expr& e);
    // An operand of a constant integer operation: constIntValueTC, or the code
    // point of a `char` constant (§5.1 converts it before the operation).
    std::optional<__int128> constIntOperandTC(const ast::Expr& e, int depth = 0);

    // fix #11351 (§10.2, §10.3, §17.14, v0.377): the values of enum constants.
    // An explicit value is a constant expression like the initializer of a
    // class `const`, so the evaluator above gives it its value: the node is
    // visited first, which types every operand, checks §13.1 and reports a
    // fault. The value is stored on the EnumConstantSymbol, where every reader
    // finds it. A constant is evaluated on demand, because a value may name a
    // `const` whose initializer names a constant of an enum declared further
    // down; one that depends on itself has no value and is refused.
    struct EnumEvaluation {
        std::vector<EnumConstantSymbol*> constants;  // in declaration order
        std::vector<const ast::Expr*> initializers;  // null: previous plus 1
        std::vector<bool> started;
    };
    std::unordered_map<const TypeSymbol*, EnumEvaluation> enumEvaluations_;
    // The constant whose explicit value is being visited, else null.
    const EnumConstantSymbol* enumValueOf_ = nullptr;
    // >0 during any such evaluation, the initializers it reaches included.
    int enumEvaluationDepth_ = 0;
    EnumEvaluation& enumEvaluationOf(const TypeSymbol& type);
    // The enum `type`, or the enums nested in `type`. A module's types come
    // before every body, a local type at its declaration.
    void computeEnumValues(TypeSymbol& type);
    void evaluateEnumConstant(const TypeSymbol& type, EnumEvaluation& all,
                              std::size_t index);
    std::optional<ImportedConstant> enumInitializerValue(const ast::Expr& e);
    // The value of an enum constant, local or imported; nullopt when it has
    // none.
    std::optional<ImportedConstant> enumConstantValueTC(
        const EnumConstantSymbol& constant);
    // §10.2, "Sibling constants": the type and the order rule of a reference to
    // a constant of the enum whose value initializer is being visited. False
    // when `constant` is not one.
    bool typeSiblingConstant(const ast::Expr& e,
                             const EnumConstantSymbol& constant);
    // The visit of a class `const` (visitMember), made once. An enum value that
    // names the constant makes it earlier than the declaration's turn.
    void visitConstMember(const ast::ConstDecl& cd);
    void visitConstMemberNamedByEnumValue(const ConstMemberSymbol& constant);
    // §2.7, *Through nesting*: what a bare name in the enum value being visited
    // denotes on a type enclosing the enum: a nested type (the enum itself
    // included, §10.2's `E.A`), or a `const` of a non-generic type.
    Symbol* nameEnclosingEnumValueTC(std::string_view name);
    std::unordered_set<const ast::ConstDecl*> visitedConstMembers_;
    // Runs `f` with the lookup state of a declaration in the body of `type`.
    template <class F>
    void inTypeBody(TypeSymbol* type, F&& f);
    // The AST initializer of a SAME-MODULE const symbol (a local `const` or a
    // class `ConstDecl`); null for an imported const, which has no AST and is
    // read off its ConstMemberSymbol or its metadata text instead (fix #3230).
    static const ast::Expr* sameModuleConstInitializer(const Symbol* s);
    std::unordered_map<const Symbol*, ImportedConstant> constantValues_;
    // A diagnostic location for `e`: its own span when the parser stamped
    // one, else the first stamped location among its leading operands (a
    // unary or binary node reached through the precedence climber carries no
    // span of its own, which printed `0:0`, #6913).
    SourceLocation constFaultLoc(const ast::Expr& e);

    // fix #4801 (§5.2 / §17.14 / §6.3 / §6.4, v0.307): the floating/decimal
    // sibling of foldIntConstExprTC. Folds a §17.14 constant expression whose
    // static type is `float`, `double`, `decimal` or an integer type to its
    // value under the run-time semantics §17.14 requires: IEEE 754 for the
    // binary floats (a `float`-typed node computes in single precision, as
    // codegen does; overflow to ±Infinity and NaN are VALUES), and the
    // runtime's own exact decimal ops for `decimal`. Accepted forms: literals,
    // `const` references (local, class-level, qualified `C.K`, and the
    // primitive-wrapper constants `double.MaxValue` / `double.NaN` / …),
    // unary `+`/`-`, binary `+ - * /` (and `mod` on decimal), parentheses (no
    // AST node), and integer subtrees via foldIntConstExprTC. nullopt for
    // anything else, and for a subexpression that itself faults (a decimal
    // overflow or division by zero, a literal that failed §4.3/§4.4
    // formation) — the conversion-site rule then stays silent rather than
    // cascading.
    struct FoldedNumConst {
        enum class Kind { Int, Float, Double, Decimal } kind = Kind::Int;
        __int128 i = 0;           // Kind::Int: within `long` or `ulong`
        double d = 0.0;           // Kind::Float (exactly a float) / Double
        std::uint32_t dec[4] = {0, 0, 0, 0};  // Kind::Decimal, bz_decimal_t
    };
    std::optional<FoldedNumConst> foldNumConstExprTC(const ast::Expr& e,
                                                     int depth = 0);

    // fix #3617 (§17.14 / §15.1 / §22.12 / §2.8.3 rule 4, v0.286): the ONE
    // bare-identifier resolver the three ExprTC §17.14 constant folds share.
    // Resolves `name` through `lookupName` (the lexical scope chain plus the
    // enclosing type's member consts, including an IMPORTED base's) to a
    // compile-time integer, consulting BOTH sources: the AST initializer when
    // the symbol has one (`ast::LocalConstDecl` / `ast::ConstDecl`), and
    // `ConstMemberSymbol::intValue` — fix #3230's wire-carried value — when it
    // does not, which is every imported const (§2.5 reconstructs the symbol
    // with no AST). `depth` is the recursion depth `foldIntConst` bounds.
    //
    // It exists because this was three hand-copied lambdas and only ONE of them
    // (foldIntConstExprTC's) carried #3230's imported arm; see the definition
    // for what the other two silently answered.
    std::optional<long long> foldConstIdentTC(std::string_view name, int depth);

    // fix #4856 (§17.14 / §2.8.3 / §22.12, v0.307): a `const` reference
    // denotes that const's value, and the names in its initializer were bound
    // where it was DECLARED — visitMember's ConstDecl arm typechecks a class
    // const's initializer with `currentScope_` = the module scope and
    // `currentType_` = the declaring type, looking bare names up in value
    // position. The §17.14 folds used to follow the initializer and re-resolve
    // its names at the USE site, so a same-named local or member there
    // (`A.K := M1` read from a class that also declares `M1`) substituted the
    // wrong value. `inConstDeclScope(s, f)` runs `f` with lookup positioned as
    // that visit had it when `s` is a class const with a known declaring type
    // (otherwise `f` runs unchanged); `foldInDeclScope_` makes the folds'
    // bare-name lookups use the same value-position order the visit used.
    bool foldInDeclScope_ = false;
    template <class F>
    auto inConstDeclScope(const Symbol* s, F&& f) -> decltype(f()) {
        auto* cms = dynamic_cast<const ConstMemberSymbol*>(s);
        if (!cms || !cms->parent || !moduleScope_) return f();
        Scope* const saveScope = currentScope_;
        TypeSymbol* const saveType = currentType_;
        const bool saveFlag = foldInDeclScope_;
        currentScope_ = moduleScope_.get();
        currentType_ = cms->parent;
        foldInDeclScope_ = true;
        auto r = f();
        currentScope_ = saveScope;
        currentType_ = saveType;
        foldInDeclScope_ = saveFlag;
        return r;
    }

    // §17.14 (v0.184, #1688): does `e` contain a `/` or `mod` node whose RHS
    // folds to a compile-time zero, using the SAME identifier resolution as
    // foldIntConstExprTC (lexical-scope `lookupName`, not a type's member-
    // const list)? Called when foldIntConstExprTC(e) returns nullopt for a
    // local `const` initializer, to give the specific div/mod-by-zero
    // diagnostic instead of silently accepting the expression (which then
    // compiled and deferred the fault to a runtime DivideByZeroException).
    //
    // fix #11497 (§15.1 / §17.14, v0.377): `requireProvenZero` narrows the
    // reading to the PROVEN one — only a divisor that FOLDS TO ZERO is
    // reported. The conservative reading (an unfoldable divisor is reported
    // as a possible division by zero) is the local `const` INITIALIZER's,
    // where the rule is about the initializer's fold; for an inline-array
    // SIZE it would report a division by zero for a size that merely names a
    // constant this pass has not bound yet.
    bool localConstDivByZeroTC(const ast::Expr& e,
                               bool requireProvenZero = false);

    // §6.5 / §17.14 (v0.242, #3045): the shift count's domain is
    // `0 .. width−1` of the LEFT (shifted) operand's type — the operand's own
    // SOURCE type, because §6.5 keeps the count out of §6.2's promotion ("a
    // narrower left operand is *not* widened to match a wider count (`byte <<
    // int` yields `byte`, not `int`)"), so `byte << k` has domain `0..7`.
    // A count that is a compile-time constant (§17.14) outside the domain is a
    // COMPILE ERROR reported here; a non-constant count raises
    // `OverflowException` at runtime (§31.4; codegen's emitShiftCountInDomain).
    // `leftTy` is the left operand's (or, for `<<=`/`>>=`, the target's) type;
    // a nullable `T?` carries the underlying `T`'s domain (§7.11 lifts the
    // operator where `T` defines it). `opSpelling` is the operator as written
    // (`<<`, `>>`, `<<=`, `>>=`) so the compound forms name themselves.
    // `fallbackLoc` is used when the count expression carries no span (a
    // unary-minus node, `x << -1`, has an unset span — the diagnostic would
    // otherwise point at 0:0).
    void checkShiftCountDomain(const TypeRef* leftTy,
                               const ast::Expr& countExpr,
                               std::string_view opSpelling,
                               SourceLocation fallbackLoc);

    // fix #4843 / §5.3 / §5.2 / §17.14 (v0.307): `T?(x)` carries "its
    // constant-operand compile error (§5.2, §5.4)" — `T?(x)` is `T(x)` for
    // §5.2's constant-operand rule. The non-nullable arm of the rule
    // already runs in `typeCall` for the `CallExpr` shape (`T(x)`); the
    // nullable arm runs through this helper from the `NullCondCallExpr`
    // handler in ExprTypecheck_Exprs.cpp (`T?(x)`, where `?(` parses as a
    // 2-char punctuator). `target` is the cast's destination primitive
    // type; `targetName` is its textual spelling (e.g. `"int"` for
    // `PrimitiveType::Int`) for the diagnostic; `operand` is the
    // conversion's single argument; `loc` is the source location for the
    // diagnostic. The decimal-fault arm of `foldNumConstExprTC` already
    // emits its own §17.14 error at the constant expression (#4844); this
    // helper adds the integer-narrowing and float/double/decimal → integer
    // checks so `uint?(-1)` and `int?(1.0e30)` are §5.2 compile errors at
    // the conversion site.
    void checkNullableCastConstantOperand(const ast::Expr& operand,
                                          PrimitiveType target,
                                          std::string_view targetName,
                                          SourceLocation loc);

    // §15.1 (issue #734): fold a LOCAL-`const` inline-array size onto its
    // resolved TypeRef. Member/module consts are folded earlier (type
    // resolution); a local const is only in scope during this pass, so when a
    // local declaration's type is `[N]T` with N still unfolded (arraySizeValue
    // < 0) and N resolves to in-scope local consts, set arraySizeValue so
    // codegen builds `[N x T]` rather than a flat scalar. No-op otherwise.
    void foldLocalConstArraySize(TypeRef* declType);

    // §12.7: collect the flow-narrowings that an `if`/`elif` condition
    // establishes for one branch. `forTrueBranch` selects the controlled
    // (then) block (`x is T` narrows there; `x is not T` does not) versus the
    // `else` branch (`x is not T` narrows there; `x is T` does not). Each
    // narrowing maps the tested variable's resolved symbol to the test type's
    // resolved TypeRef. `and`-joined tests contribute all their narrowings to
    // the true branch (§12.7), and (fix #3877, v0.294) `or`-joined tests
    // contribute all their FALSE-facts to the false branch — the De Morgan
    // dual. The condition must already have been visited so operand symbols
    // and the test type are resolved. Entries are written into
    // `narrowings_`; the caller saves/restores the map for block scoping.
    void collectNarrowings(const ast::Expr* cond, bool forTrueBranch);

    // §12.7 helper: if `cond` is a `<simple var> is T` / `is not T` test that
    // narrows in the requested branch, record the narrowing for the variable's
    // symbol. Returns true iff a narrowing was applied.
    bool narrowFromTypeTest(const ast::Expr* cond, bool forTrueBranch);

    // fix #6082 (§7.4 *How narrowing is established*, §19.4, v0.338): "a
    // `when` guard (§19.4, narrowing that arm's body)". One instance per
    // `case` arm, declared in the block that visits the arm's guard and body:
    // `seed` runs collectNarrowings over the already-visited guard for its
    // TRUE branch, and the destructor — at the end of that block, i.e. after
    // the body — takes the guard's facts back out, so they never reach a later
    // arm or the code after the construct. The un-seeding is the same
    // INTERSECTION with the arm-entry snapshot the scrutinee-less `when` arms
    // use (#2258: a fact the body invalidated stays dropped). One refinement:
    // a type fact the guard REPLACED (`if o is A then … when o is B`) is put
    // back to its entry value first, provided the guard's own fact is still in
    // force, so the enclosing narrowing survives the arm as it did before
    // guards narrowed anything.
    struct ArmGuardFacts {
        ExprTC& tc;
        bool seeded = false;
        std::unordered_map<Symbol*, TypeRef*> entryTypes;
        std::unordered_set<Symbol*> entryNull;
        std::unordered_set<Symbol*> entryInit;
        std::set<std::pair<std::uint32_t, std::uint32_t>> entryField;
        std::vector<std::pair<Symbol*, TypeRef*>> seededTypes;
        explicit ArmGuardFacts(ExprTC& t) : tc(t) {}
        ArmGuardFacts(const ArmGuardFacts&) = delete;
        ArmGuardFacts& operator=(const ArmGuardFacts&) = delete;
        void seed(const ast::Expr& guard) {
            entryTypes = tc.narrowings_;
            entryNull = tc.nullNarrowed_;
            entryInit = tc.initNarrowed_;
            entryField = tc.fieldNarrowed_;
            seeded = true;
            tc.collectNarrowings(&guard, /*forTrueBranch=*/true);
            for (auto it = tc.narrowings_.begin();
                 it != tc.narrowings_.end();) {
                auto e = entryTypes.find(it->first);
                if (e != entryTypes.end() && e->second == it->second) {
                    ++it;
                    continue;
                }
                // pending #6141: a guard's type test of a mutably captured
                // local (any write inside a lambda, whatever the right-hand
                // side) keeps base behaviour (no narrowing of the arm body),
                // although §7.4 (v0.338) admits it while no call intervenes.
                // Narrowing it makes such programs compile, and a lambda's
                // assignment of an owned value leaks (#6141). Remove this
                // carve-out when #6141 lands.
                if (it->first &&
                    tc.mutablyCapturedNames_.count(it->first->name)) {
                    if (e != entryTypes.end()) {
                        it->second = e->second;
                        ++it;
                    } else {
                        it = tc.narrowings_.erase(it);
                    }
                    continue;
                }
                seededTypes.emplace_back(it->first, it->second);
                ++it;
            }
        }
        ~ArmGuardFacts() {
            if (!seeded) return;
            for (const auto& [sym, ty] : seededTypes) {
                auto cur = tc.narrowings_.find(sym);
                if (cur == tc.narrowings_.end() || cur->second != ty) continue;
                auto e = entryTypes.find(sym);
                if (e != entryTypes.end()) cur->second = e->second;
            }
            tc.intersectNarrowingSetsWith(entryNull, entryInit, entryTypes,
                                          entryField);
        }
    };

    // pending #6083 (§7.4 / §12.7 / §19.1, v0.338) — two shapes whose type
    // narrowing the spec text does not settle:
    //   (1) the code after an `if` statement on whose every surviving path a
    //       type test of `x` held — `if x is not T then return; end;`, the
    //       same with `throw`/`break`/`continue`, with `elif`/`else` branches
    //       that leave too, and the positive spelling
    //       `if x is T then … else return; end;` — and
    //   (2) the scrutinee carrier inside a type-pattern arm
    //       (`case x of T => …`, `case x of var q: T => …`).
    // Neither is a §12.7 narrowing in this compiler: `x` keeps its declared
    // type there, exactly as before. What IS recorded, for a carrier whose
    // DECLARED type is `Object` or a built-in exception class, is that the
    // test happened — and the only reader is checkAssignable's two #6023
    // downcast rejections, which decline to fire for `x` → `T` (or a base of
    // `T`) while the record is in force. Those two conversions compiled and
    // ran correctly before #6023 (through the unchecked downcast it removes),
    // so rejecting them now would decide #6083 by side effect; a user-class
    // carrier, which was already rejected here, records nothing and stays
    // rejected. To be deleted in whichever direction #6083 is ruled.
    //
    // A record lives in `narrowings_` under a private KEY symbol — one per
    // (carrier, tested type), never returned by any name lookup — so it is
    // block-scoped, loop-joined and lambda-dropped by the machinery that
    // already does that for a real narrowing, without a second set of
    // snapshots at every site. No read consults a key, so it changes no
    // expression's type. Two successive tests of one carrier
    // (`if x is not B then return; end; if x is not A then return; end;`)
    // hold two records, and either admits. The one site that machinery gets
    // wrong for a real narrowing is the `if` statement's own join (#6113: it
    // restores the entry map, so a fact a branch dropped comes back); the
    // records are joined there separately (see the IfStmt handler), as the
    // intersection of the surviving paths.
    struct PendingTypeFactKey {
        Symbol* key = nullptr;
        TypeRef* tested = nullptr;
    };
    std::unordered_map<Symbol*, std::vector<PendingTypeFactKey>>
        pendingTypeFactKeys_;
    std::unordered_set<Symbol*> pendingTypeFactKeySet_;
    bool isPendingTypeFactCarrier(Symbol* sym);
    // Puts the record in force; returns its key (null when nothing recorded).
    Symbol* recordPendingTypeFact(Symbol* carrier, TypeRef* fact);
    void erasePendingTypeFact(Symbol* carrier);
    // True iff `fromExpr` is a bare read of a carrier with a record in force
    // whose tested type is `to` or converts to it by §5.1 (ignoring `?`).
    bool pendingTypeFactAdmits(const ast::Expr* fromExpr, TypeRef* to);
    // Shape (1): record the type tests `cond` establishes on its true path
    // (`x is T`, and `and`-joined such tests) or on its false path
    // (`x is not T`, and `or`-joined such tests — false only when every
    // operand is false). `not (…)` records nothing either way (§7.4: a type
    // fact is "never" established "by `not`-composition").
    void recordPendingCondTypeFacts(const ast::Expr* cond, bool forTrueBranch);
    // The records in force (the key entries of `narrowings_`).
    std::unordered_map<Symbol*, TypeRef*> pendingTypeFactsInForce() const;
    // Shape (2): RAII over one arm of a `case` with a scrutinee.
    struct PendingArmTypeFact {
        ExprTC& tc;
        Symbol* key = nullptr;  // set only when this arm put the record in force
        std::vector<Symbol*> addedMarks;  // #6114 loop-iteration marks it added
        PendingArmTypeFact(ExprTC& t, const ast::Expr* scrutinee,
                           const ast::Pattern* pattern);
        PendingArmTypeFact(const PendingArmTypeFact&) = delete;
        PendingArmTypeFact& operator=(const PendingArmTypeFact&) = delete;
        ~PendingArmTypeFact();
    };

    // §7.4 / §8.4 helper: if `cond` is a `<simple var> <> null` / `= null`
    // test that narrows in the requested branch (`<> null` narrows the true
    // branch, `= null` narrows the else branch — and `is not null` / `is null`
    // desugar to these by the parser), record the variable's symbol in
    // `nullNarrowed_` (known non-null). Returns true iff a narrowing was
    // applied. (issue #418)
    bool narrowFromNullTest(const ast::Expr* cond, bool forTrueBranch);

    // §7.4 (v0.214, #2085/#2116) helper: if `cond` is a
    // `<readonly-field path> <> null` / `= null` test whose operand is a
    // trackable readonly-field access path (see readonlyFieldPathOf), record
    // its (rootId, fieldId) key in `fieldNarrowed_` for the narrowing branch.
    // Excluded inside the field's declaring-type construction window (the rule
    // does not apply there — §7.4/§22.8). Returns true iff a field-narrowing
    // fact was recorded.
    bool narrowFromFieldNullTest(const ast::Expr* cond, bool forTrueBranch);

    // fix-forward #8099 (§7.4 / §12.7, v0.355): the `is <function type>` /
    // `is not <function type>` twin of narrowFromFieldNullTest for a
    // readonly nullable FUNCTION-typed field path. Records §7.4's null fact
    // in `fieldNarrowed_` (never a §12.7 retype — that is #5550); declined
    // in the construction window and at a `ref`-parameter root (#5522).
    // Returns true iff a field-narrowing fact was recorded.
    bool narrowFromFieldTypeTest(const ast::Expr* cond, bool forTrueBranch);

    // §7.4 (v0.214, #2085/#2116): the FIELD-ONLY establishment walk used to
    // (re)seed `fieldNarrowed_` for a branch context without touching
    // `nullNarrowed_`/`narrowings_` — the same condition shapes
    // collectNarrowings covers (a single null test, `and`-composition for the
    // true branch), field facts only. Used by the if-statement walk to give an
    // elif CONDITION its correct entry state (entry + preceding conditions'
    // false-branch facts) before it is visited — the legacy sets skip that
    // reset and leak the preceding branch BODY's state into the condition's
    // gates (pre-existing local hole, filed separately from lane #2116).
    void collectFieldNarrowings(const ast::Expr* cond, bool forTrueBranch);

    // §7.4 (v0.214, #2085/#2116): if `e` denotes a trackable nullable
    // `readonly`-field access path — exactly ONE field off an admitted root
    // (`this`/`base`/bare implicit-this, a NON-GENERIC type name for a static
    // readonly, or a local/parameter for `local._f`) — return its
    // (rootId, fieldId) narrowing key. `assignIds` selects the two modes:
    // TRUE (establishment) assigns fresh dense ids as needed; FALSE
    // (consultation/invalidation) only reuses ids handed out earlier — a path
    // whose ids were never assigned cannot be in `fieldNarrowed_`, so nullopt
    // is returned without mutating the id table (keeps consultation
    // side-effect-free). Recognition resolves symbols through the PURE
    // `ctx_.exprSymbol` side table stamped by the operand's earlier visit —
    // no lookupName (which can record §22.5 forward-param hits), no TypeRef
    // creation — so recognizing-and-declining leaves the compiler state
    // untouched (#2116 determinism audit).
    //
    // #2114: a `TypeName._s` root whose TypeName is GENERIC (spelled type
    // arguments, or a TypeSymbol with generic params) is NOT trackable: sema
    // shares one FieldSymbol across instantiations while codegen gives each
    // instantiation separate static storage (probe on record with #2114), so a
    // shared key would let `Cache<int>._s <> null` admit `Cache<string>._s.M`.
    // A BARE static field of the enclosing generic type stays trackable — one
    // body has a single instantiation context. Conservative decline-with-
    // reasons; lifting needs instantiation-aware keys (#2114 stays open).
    std::optional<std::pair<std::uint32_t, std::uint32_t>>
        readonlyFieldPathOf(const ast::Expr* e, bool assignIds);

    // §7.4 / #2116: dense-id accessors for `narrowFactIds_` (its ONLY
    // accessors — the table is never iterated). narrowFactIdOf assigns on
    // first use (deterministic first-tracking-use order); narrowFactIdIfTracked
    // is the read-only probe returning 0 for "never tracked" (0 is the ambient
    // root id, never assigned to a symbol).
    std::uint32_t narrowFactIdOf(const Symbol* s);
    std::uint32_t narrowFactIdIfTracked(const Symbol* s) const;

    // §7.4 (v0.214, #2085/#2116): the resolved TypeRef of a field symbol (body
    // field or positional-record parameter), or null when unresolved. Pure
    // side-table reads.
    TypeRef* fieldTypeOf(const FieldSymbol* fs);

    // §7.4 (v0.214, #2085/#2116): true iff `fs` carries the `readonly` modifier.
    static bool isReadonlyField(const FieldSymbol* fs);

    // #6023 review (F2): true iff `e` is a bare read of a `readonly` field —
    // `_f`, `this._f`, `base._f` or `X._f`. checkAssignable's two #6023
    // downcast rejections leave such a source on the permissive path it had
    // before #6023: §12.7 (v0.338) narrows a `readonly` field by `is`, but
    // this compiler does not yet (#5550), so a rejection would turn the
    // spec's own spelling into a false reject.
    bool isReadonlyFieldRead(const ast::Expr* e);

    // §7.4 (v0.214, #2085/#2116): drop every readonly-field fact rooted at
    // `root` (a local that was reassigned, passed `ref`/`out`, or mutably
    // captured — the path's facts ride the root). A no-op for a symbol that was
    // never tracked. Ambient-rooted facts (rootId 0) are never dropped — a
    // readonly field has no writer outside its construction window (§7.4).
    void dropFieldFactsRooted(const Symbol* root);

    // §7.4 / #2116: replace `fieldNarrowed_` with its intersection with
    // `other` — the all-paths join used by the if-statement walk, the loop
    // join, and the case-arm join. Pure set algebra over integer keys:
    // membership of the result is independent of container iteration order.
    void intersectFieldFactsWith(
        const std::set<std::pair<std::uint32_t, std::uint32_t>>& other);

    // §22.4 (v0.183, #1585) caller-side narrowing: if `cond` is a call to a
    // method that declares a `when true`/`when false` out-nullability
    // postcondition, and the requested branch is the one where the result
    // equals the stated constant, record the out recipient in `nullNarrowed_`
    // (known non-null). Returns true iff any narrowing was applied. The call
    // was already visited (so `cond`'s callee resolved and out-recipient
    // symbols are bound), and the #1188 out-argument invalidation already
    // cleared the recipient — this re-establishes it on the matching branch.
    bool narrowFromOutPostcond(const ast::Expr* cond, bool forTrueBranch);
    bool narrowFromBuiltinShapeA(const ast::CallExpr* ce, bool forTrueBranch);

    // The resolved declared TypeRef of a local or parameter symbol, or null for
    // any other symbol kind (or when the type is unresolved). Used by
    // null-narrowing to compute the non-nullable form.
    TypeRef* declaredTypeOf(Symbol* sym);

    // §7.4 (issue #418): is `sym` a simple variable currently known non-null?
    // True when it is in `nullNarrowed_` OR (if `initNarrow` is true) in
    // `initNarrowed_` OR has a §12.7 type-narrowing (always to a non-nullable
    // form) OR its declared type is non-nullable. The §7.11 operator gates pass
    // initNarrow=false to exclude init-narrowing.
    bool isKnownNonNull(Symbol* sym, bool initNarrow = true);

    // §7.4 / §7.11 (v0.286, #3298): the ONE "is this operand read as
    // non-null here?" test. §7.11 reads an operand's STATIC type and states
    // that "an operand that §7.4 has narrowed non-null is a non-nullable
    // operand and the ordinary operator applies to it unchanged" — so every
    // §7.11 gate (binary arithmetic/bitwise/shift, relational, unary, the
    // #1575 `string?` ordering guard, the §17.5 `in`-over-a-range gate) has to
    // ask exactly this question. It was spelled FIVE times, each an independent
    // copy of the same lookup; a sixth copy is how the family drifts.
    //
    // §7.4 narrows TWO kinds of storage and this consults both:
    //   * a simple local or parameter — `nullNarrowed_` / `narrowings_` /
    //     `initNarrowed_` (if initNarrow is true), via isKnownNonNull
    //     (`this`/`base` are never narrowable operands);
    //   * a `readonly` FIELD path (`this._f`, `TypeName._s`, `local._f`) —
    //     `fieldNarrowed_`, v0.214/#2085/#2116, admitted because a readonly
    //     field has no writer after construction and so no TOCTOU hazard.
    // A MUTABLE field or a property never narrows and is excluded by both.
    bool isNarrowedNonNullRead(const ast::Expr* e, bool initNarrow = true);

    // §7.11 (v0.286, #3298): the static type an operand is READ AT, which is
    // the declared type with the nullable flag dropped when
    // `isNarrowedNonNullRead` holds. Returns `declared` unchanged for every
    // other operand, so a caller can normalize both operands once and then
    // compute §6.2 promotion and the result type without a narrowing special
    // case of its own.
    TypeRef* operandStaticTypeAt(const ast::Expr* e, TypeRef* declared);

    // §19.1 / §19.6 (v0.311, #5189 / #5167): "Wherever §19 reads the
    // scrutinee's nullability it reads the scrutinee's static type after §7.4
    // narrowing at the `case` (the null fact alone)." Like
    // `operandStaticTypeAt` but applies to every TypeRef kind — not just
    // Primitive — because a §7.4-narrowed record / enum / choice scrutinee
    // is non-nullable for §19.6's exhaustiveness verdict and §21.7's
    // statement-`case` totality grant. Returns `declared` unchanged for
    // every scrutinee `isNarrowedNonNullRead` does not establish, so the
    // helper is invisible to a non-narrowed case (the declared nullable
    // bit is what §19.6 already reads at an un-narrowed scrutinee).
    TypeRef* scrutineeTypeAfterNarrowing(const ast::Expr* scrutinee,
                                         TypeRef* declared);

    // §19.3 / §16.6 / §7.11 (v0.286, #3298; v0.310, #5143 ruling): reject a
    // relational or range pattern in `arms` when the scrutinee's static type
    // is nullable — EXCEPT when the scrutinee Expr is a §7.4-narrowed
    // non-null read of the nullable scrutinee. Shared by the CaseExpr and
    // CaseStmt sites — the two forms take the same rule and the same
    // diagnostic, and §19.3 keys the rejection on the pattern's KIND, not on
    // which bounds are written.
    void checkOrderingPatternsOverNullableScrutinee(
        const TypeRef* scrutTy, const std::vector<ast::CaseArm>& arms,
        const ast::Expr* scrutinee = nullptr);

    // §19.3 / §16.6 (v0.313, #5235): reject a relational or range pattern
    // whose scrutinee type defines NO ordering — currently `Object`, which
    // lowers to a heap pointer and admitted `icmp sgt ptr %obj, i32 5`
    // (malformed IR, `verifyModule` failure). The sibling nullable-scrutinee
    // rule above is the NULLABILITY half of the same §19.3 requirement; this
    // is the "has an ordering at all" half. Shared by the CaseExpr and
    // CaseStmt sites so the two spellings cannot drift. Narrow by design: a
    // user type that DECLARES comparison operators is left alone pending the
    // #5269 ruling.
    void checkOrderingPatternsOverUnorderedScrutinee(
        const TypeRef* scrutTy, const std::vector<ast::CaseArm>& arms,
        const ast::Expr* scrutinee);

    // §19.3 (v0.313, #5235 fix-forward): the single-pattern half of
    // `checkOrderingPatternsOverUnorderedScrutinee`, factored out for the
    // reason `checkOrderingPatternOverNullableType` below was (#3692): a
    // destructuring SLOT's sub-pattern is matched against the SLOT's own
    // declared type, which need not be the arm scrutinee's type, so the
    // "has an ordering at all" half of the same §19.3 requirement must be
    // keyed on `ty` — the slot type — at the same five slot-resolution sites
    // the nullable sibling already serves.
    //
    // MEASURED: with the arm-level gate alone, `record Q(A: Object)` +
    // `case o of Q(> 5)` (an Object scrutinee, relational in the SLOT) still
    // emitted `icmp sgt ptr %16, i32 5` — the verbatim defect #5235 exists to
    // eliminate, reached by a different spelling. §19.3: "Each slot's
    // right-hand side is a full pattern … a range, a relational, …", compared
    // under the ordering of the slot's type; `Object` has none, exactly as at
    // the arm. Same narrow scope: `PrimitiveType::Object` only, so an ordered
    // slot type (`record Q(A: int)` + `Q(> 5)`) is untouched, and the
    // user-declared-operator question stays #5269's open spec-question.
    // Returns true iff this call issued a §19.3 diagnostic for the pattern
    // (or any alternation member descended into). The arm-level caller in
    // `ExprTypecheck.cpp` walks each arm and stops on the first true return,
    // preserving "one diagnostic per `case`, at the first offending pattern"
    // while ensuring a relational in arm[1+] still diagnoses
    // (#5235-ff2-rv regression: the previous caller returned unconditionally
    // after arm[0], letting malformed IR through). Slot callers ignore the
    // return value — a slot has no "next pattern" to walk.
    bool checkOrderingPatternOverUnorderedType(const TypeRef* ty,
                                               const ast::Pattern* pat);

    // §19.3 (v0.294, #3692): the single-pattern walk `
    // checkOrderingPatternsOverNullableScrutinee` runs per arm — factored out
    // so a destructuring SLOT's sub-pattern can be checked against ITS OWN
    // declared type (which need not be the arm scrutinee's type) at all four
    // slot-resolution sites (CaseExpr x CaseStmt, record x choice payload)
    // without a fifth copy of the walk. §19.3: "Each slot's right-hand side is
    // a full pattern … a binding, `_`, a constant, `null`, a range, a
    // relational, …" — the relational/range rejection is the same rule the
    // arm form already has, keyed on the SLOT's declared type, not the
    // scrutinee's.
    void checkOrderingPatternOverNullableType(const TypeRef* ty,
                                              const ast::Pattern* pat);

    // fix #3938 (§19.3 / §14.1, v0.294): each pending nested
    // DestructuringPattern carries its own ALREADY-SUBSTITUTED scrutinee
    // TypeRef — the slot in the parent pattern whose substituted type is
    // this nested pattern's scrutinee type — so the walk can substitute
    // the next level's bare generic-parameter fields (`Outer(Box(1..5, 1),
    // 9)` against `Outer<int?>` needs the nested `Box<T>` slot seen as
    // `Box<int?>`, not the bare `Box<T>` template) the same way the four
    // caller loops already do via `substituteGenericFieldType(fieldTy,
    // scrutTy)`. #3898 left this walker untouched: it re-derived each
    // nested pattern's record purely by NAME and received no scrutinee
    // TypeRef at all, so a generic record slot nested one level down (or
    // nested inside a choice-case payload) wrongly admitted a
    // range/relational pattern over the substituted nullable type.
    struct PendingNestedDestructuring {
        const ast::DestructuringPattern* pat;
        TypeRef* scrutTy;
    };

    // #726 / §19.3 / #3909 / #3938 (§35.5, v0.294): the ONE "bind names
    // inside a NESTED DestructuringPattern sub-pattern" walk
    // (`Outer(Inner(v), b)`). Before #3909, this walk existed ONLY inline
    // in the two RECORD-scrutinee DestructuringPattern handlers (CaseExpr
    // in ExprTypecheck_Exprs.cpp, CaseStmt here) — copy-pasted between
    // them — and the two CHOICE-case-payload handlers had no equivalent
    // at all, so `Wrap(Inner(v)) => v` over a choice case left `v`
    // unresolved even though the identical shape over a record
    // (`Outer(Inner(v)) => v`) worked. Factored out here (mirroring the
    // #3692 checkOrderingPatternOverNullableType precedent just above,
    // the same "four call sites, one walk" shape) so the CHOICE handlers
    // gain the capability by calling this, rather than by copying the walk
    // a THIRD and FOURTH time — landing #3909 this way REDUCES the count
    // of raw copies (2 -> 0 hand-copies, 1 shared implementation) while
    // adding the missing choice-side capability.
    //
    // Before #3938 the function took `subPatterns` (the OUTER pattern's
    // own slot list) and built its own worklist by name-only lookup of
    // any nested `DestructuringPattern` inside `subPatterns`. That lost
    // the parent slot's substituted type — the very thing §19.3's
    // nullable-ordering-pattern clause keys on — so the substitution the
    // four caller loops already compute for their OWN top-level slot was
    // thrown away one level down. #3938 changes the signature to take
    // the worklist directly (each pending pattern pre-tagged with its
    // own substituted scrutTy) so the substitution threads through any
    // depth of generic-record nesting.
    //
    // #1281: sets each nested binding's declType from its inner record's
    // positional field so a member access on a nested class/record
    // binding in the arm body resolves (a null declType left
    // `Outer(Inner(x)) => x.Id` unresolved / miscompiled).
    void bindNestedDestructuringNames(
        Scope& armScope,
        std::vector<PendingNestedDestructuring> nestedWork);

    // §7.4 (issue #418): update `nullNarrowed_` for an assignment of a value of
    // `valueType` to the simple variable `sym` — a non-null value makes it
    // known-non-null; a (possibly-)null value clears that knowledge. `value`
    // is the assigned expression where the caller has it (see
    // `valueProvesNonNull` for why the type alone is not sufficient).
    void narrowOnAssignment(Symbol* sym, const TypeRef* valueType,
                            const ast::Expr* value = nullptr);

    // §7.4 (v0.286, #3298): does this assigned/initialising VALUE prove the
    // target non-null? The rule was spelled `!valueType->nullable` at all three
    // establishment sites, and that is wrong for a §5.3 constant-narrowed
    // literal: `var a: byte? := 3;` retypes the literal to the TARGET type
    // `byte?`, so the type test said "possibly null" about the constant 3 and
    // no narrowing was established. `int?`/`long?`/`double?` were unaffected
    // (their literals keep a non-nullable type), which made §7.4 — and every
    // rule reading it, §7.11's operator gate included — answer differently for
    // `byte?` than for `int?` at identical shapes. A literal is never `null`
    // except `NullLiteralExpr`, so consulting the expression settles it.
    bool valueProvesNonNull(const ast::Expr* value, const TypeRef* valueType);

    // §7.4 (#2258): reduce the three live narrowing sets to their INTERSECTION
    // with one snapshot — the single primitive every all-paths join and every
    // "un-seed what this construct established" restore is built from. Keeping
    // the current sets' DROPS is the point: a restore written as an ASSIGNMENT
    // (`nullNarrowed_ = saved;`) RESURRECTS a fact the visited sub-expression
    // legitimately invalidated per §7.4 "How narrowing is invalidated" (a
    // `ref`/`out` argument, a call/`await` on a mutably-captured local), which
    // is a silent compile-ACCEPT of a null dereference. An intersection keeps
    // the drop and still discards whatever the construct itself SEEDED (absent
    // from the snapshot). Pure set/map algebra over integer keys and pointer
    // identity — order-independent, so it is deterministic across shard
    // processes (#2116).
    // fix #6115 (§7.4 "How narrowing is invalidated", §12.7, v0.338): the
    // locals whose narrowing the LEFT operand of an `and` / `or` established
    // and the RIGHT operand's evaluation then invalidated — `q is B and
    // Rs(ref q, alt)`, `s <> null and Clear(ref s)`, `q is B and mutb()` with
    // `q` mutably captured. The right operand runs after the left one's test,
    // so on the path where the whole condition holds the left fact is already
    // dead. Recorded by the and/or visit (visitChildren), keyed by the
    // operator node, and consumed by collectNarrowings, which is what every
    // construct that narrows from a condition calls (`if`/`elif`, `while`,
    // the conditional expression, `when` guards): it drops these locals'
    // facts between collecting the left operand and the right one.
    std::unordered_map<const ast::Expr*, std::vector<Symbol*>> condSpoiled_;
    void recordCondSpoiled(
        const ast::Expr* node,
        const std::unordered_set<Symbol*>& seededNull,
        const std::unordered_set<Symbol*>& seededInit,
        const std::unordered_map<Symbol*, TypeRef*>& seededNarrowings);
    void dropCondSpoiled(const ast::Expr* node);

    void intersectNarrowingSetsWith(
        const std::unordered_set<Symbol*>& otherNull,
        const std::unordered_set<Symbol*>& otherInit,
        const std::unordered_map<Symbol*, TypeRef*>& otherNarrowings,
        const std::set<std::pair<std::uint32_t, std::uint32_t>>& otherField);

    // §7.4 (issue #2118): after a loop body (which may execute ZERO times),
    // reduce the current narrowing state to the intersection of what holds on
    // the zero-iteration path (`entryNull` / `entryInit` / `entryNarrowings`,
    // captured before the body) and what the body left (the current
    // `nullNarrowed_` / `initNarrowed_` / `narrowings_`). A fact ESTABLISHED
    // inside the body is dropped (absent from the entry sets); an entry fact the
    // body INVALIDATED is dropped (the body walk removed it, so it is absent
    // from the current sets); an entry fact the body left untouched survives
    // (present in both). Result membership is a pure set intersection,
    // independent of container iteration order and emitting no diagnostic, so it
    // is deterministic across shard processes (#2116).
    // #2116: `entryField` joins `fieldNarrowed_` under the same
    // zero-iteration-path intersection rule.
    // #2152: `edges` folds each break/continue edge snapshot into the same
    // intersection — both edge kinds can reach the after-loop point (break
    // directly; continue via the cond re-check on cond-false), so an edge that
    // left a local possibly-null drops it from the after-loop state.
    void intersectNarrowingSetsAfterLoop(
        const std::unordered_set<Symbol*>& entryNull,
        const std::unordered_set<Symbol*>& entryInit,
        const std::unordered_map<Symbol*, TypeRef*>& entryNarrowings,
        const std::set<std::pair<std::uint32_t, std::uint32_t>>& entryField,
        const LoopEdgeNarrowing& edges);

    // §7.4 (#2152): snapshot the live narrowing state at a `break`/`continue`
    // edge into the TARGET loop's collector. `targetOffset` is the nesting
    // offset resolved by checkLoopJumpTarget (0 = innermost loop). Bounds-
    // checked so an erroneous jump (unknown label, jump outside any loop)
    // snapshots nothing — `loopEdgeNarrowing_` runs parallel to
    // `loopLabelStack_`, whose size equals `loopDepth_`.
    void recordLoopEdgeNarrowing(int targetOffset, bool isContinue = false);

    void visitTopDecl(const ast::TopDecl& d);

    // Param-symbol lookup for the in-progress method/ctor on currentType_.
    const std::vector<Symbol*>* paramSymbolsOf(const ast::Member& m) const;

    // §35.5 / §19.3 (#2047 follow-up): recover the scrutinee type of a `case`
    // whose scrutinee is `this` / `base` inside a CHOICE instance method. Sema
    // leaves `this` untyped for a named-type method (the same posture as a record
    // `this`), so `ctx_.exprType(this)` is null and the choice-case-first pattern
    // resolution would be skipped — letting a pattern head that names a case
    // (`Ok`) fall through to general name lookup and collide with a same-named
    // user CLASS (the §35 spec rule is "a case name resolves to a case pattern,
    // never a type test"). When `scrutTy` is null and the scrutinee is
    // `this`/`base` in a choice method, returns a Named TypeRef for the enclosing
    // choice; otherwise returns `scrutTy` unchanged. `this` stays globally
    // untyped (codegen recovers the runtime value on its own path).
    TypeRef* recoverChoiceThisScrutTy(const ast::Expr* scrutinee,
                                      TypeRef* scrutTy);

    // Build a method scope (params on top of module scope), then visit
    // body. Locals are registered into this scope as visitStmt walks
    // LocalDecls.
    // §22.16 (v0.203, #2053): when `clauses` is non-null, each clause's
    // expression is visited in the SAME method scope (parameters + this +
    // enclosing statics in scope; body locals are not — they have not been
    // registered yet), and each clause's expression is checked to be of
    // type `bool`. Clauses are visited independently of the body so a
    // clause never observes a body local.
    void runMethodBody(
        const std::vector<ast::Param>& params,
        const std::vector<std::unique_ptr<ast::Stmt>>* stmts,
        const ast::Expr* exprBody,
        const std::vector<Symbol*>* paramSyms,
        const std::vector<ast::ContractClause>* clauses = nullptr,
        std::unique_ptr<ast::Expr>* exprBodySlot = nullptr);

    // §22.4 (v0.183, #1585) callee-side check: at a point where the body
    // returns the value `returnValue` (a `return E;` or the expression body of
    // an expression-bodied method), verify that every out-nullability
    // postcondition param whose stated constant this path may produce is
    // provably non-null. Uses §7 narrowing (`collectNarrowings` of the returned
    // expression) so `return conn <> null;` discharges a `when true` clause and
    // a path returning the other constant carries no obligation. A no-op unless
    // the enclosing bool method declares postcondition params.
    void checkOutPostcondAtReturn(const ast::Expr* returnValue,
                                  SourceLocation loc);
    // §22.4 (v0.183, #1585): the out-nullability postcondition params of the
    // method body currently being walked — (param symbol, whenTrue) pairs.
    // Populated in `runMethodBody` only for a bool-returning method; cleared
    // across a nested lambda body so a lambda `return` never discharges the
    // enclosing method's clause. Saved/restored by `runMethodBody`.
    std::vector<std::pair<ParameterSymbol*, bool>> currentOutPostconds_;

    // §7.4 (v0.182, #1566): recompute `mutablyCapturedNames_` from a method body
    // (its statements and/or expression body). Syntactic full-body scan: records
    // the name of every local/parameter assigned or passed `ref`/`out` inside any
    // lambda, excluding a lambda's own parameters (which shadow an outer name).
    void computeMutablyCaptured(
        const std::vector<std::unique_ptr<ast::Stmt>>* stmts,
        const ast::Expr* exprBody);

    // §7.4 (v0.182, #1566): drop the null-narrowing (and any §12.7 type-
    // narrowing) of every currently-narrowed local whose name is in
    // `mutablyCapturedNames_`. Called at each control-transfer operation inside a
    // controlled block; a no-op when nothing in the body is mutably captured.
    void invalidateCapturedNarrowings();

    void visitMember(const ast::Member& m);

    // §22.12 (#747 R42): true iff `e` is a compile-time-constant expression
    // admissible as a `const` member initializer — a literal (not an
    // interpolated string), a unary/binary/conditional expression over
    // constants, or a reference to another const / enum constant. Must be
    // called AFTER the initializer is type-checked (it reads exprSymbol).
    bool isConstInitExpr(const ast::Expr& e);

    // §22.13 (#747 R42): reject a `static readonly` field whose initializer
    // reads a `static readonly` field of the same type declared LATER. Called
    // with the FieldDecl after its initializer is type-checked.
    //
    // fix #3774 (§22.13 / §23.1, v0.286): the rule is storage-shaped, not
    // syntax-shaped — a `static readonly` AUTO-PROPERTY's initializer is
    // "a store to the backing field … in the declaring type's own static
    // initialization" (§23.1), i.e. one of the very stores §22.13 orders
    // "in textual declaration order". Both the SOURCE and the TARGET of the
    // forward reference are therefore taken over static-readonly fields AND
    // static-readonly auto-properties, which is why the core takes an
    // `ast::Member*` (the two decl kinds' common base) rather than a
    // `FieldDecl*`. The PropertyDecl overload passes `pd->autoInitializer`.
    void checkStaticReadonlyForwardRef(const ast::FieldDecl* fd);
    void checkStaticReadonlyForwardRef(const ast::PropertyDecl* pd);
    void checkStaticReadonlyForwardRefImpl(
        const ast::Member* srcDecl, std::string_view srcName,
        const std::vector<std::string_view>& srcMods, const ast::Expr* init);
    // fix #3774: is `s` a member of the current type whose STORAGE is written
    // by §22.13's textual-order static-initialization pass and declared
    // `readonly` — a `static readonly` field, or a `static readonly`
    // auto-property (§23.1's generated backing field)? Returns the symbol's
    // declared name when it is, empty otherwise.
    static std::string_view staticReadonlyStorageName(const Symbol* s);

    void visitStmt(const ast::Stmt& s);

    void visitExpr(const ast::Expr& e);

    // Slice 3h: resolve a CallExpr's return type from the callee's
    // resolved MethodSymbol.
    void typeCall(const ast::CallExpr& ce);

    // §35.3 (v0.338, #6119): the §22.5 binding + §5.1 argument conversion
    // check of a payload-carrying case construction. See the definition in
    // ExprTypecheck_Exprs.cpp.
    void checkChoiceCaseConstruction(const ast::CallExpr& ce);
    void reportPayloadFreeCaseCall(SourceLocation at, const std::string& caseName,
                                   const std::string& remedy);

    // §35.3 (v0.340, #2354) *Declared-result target-typing*: the case of the
    // current body's declared result type (nullability stripped) named
    // `name`, or null when that type is not a choice declaring such a case.
    // `*choiceOut` receives the non-nullable choice instantiation.
    const ChoiceCaseSymbol* declaredResultChoiceCase(std::string_view name,
                                                     TypeRef** choiceOut);
    // Rewrites a bare `N(args)` / `N` in the declared-result position `slot`
    // into the qualified case construction `C<…>.N(args)` / `C<…>.N` of the
    // declared result's choice, before the operand is typed. See the
    // definition in ExprTypecheck_Exprs.cpp.
    void applyDeclaredResultCaseReading(std::unique_ptr<ast::Expr>& slot);
    // The qualifier heads those rewrites synthesize, with the choice
    // instantiation each one names: resolved by symbol, never by name, so a
    // same-named local or an unimported spelling cannot capture them.
    std::unordered_map<const ast::IdentifierExpr*, TypeRef*>
        declaredResultCaseHeads_;

    // fix #4325 (§5.1 / §11.2, v0.298): `explicitSubst` is the METHOD's own
    // type-parameter → concrete-TypeRef binding for the EXPLICITLY
    // specified type arguments (`<TypeArg, …>`) at the call site, built by
    // `typeCall` (see ~L3464–L3490). Non-null only when the call wrote
    // `<…>`; threaded into `checkArgsAgainstParams` so the per-argument
    // §5.1 assignability check runs against the substituted parameter
    // type (e.g. `IHolder` from `MakeArr<IHolder>(new Widget3(s))`), not
    // the bare type parameter (`T`) — without this, a non-conforming
    // argument to an interface-typed explicit type argument silently
    // slipped past `checkAssignable`'s free-type-var fallback and
    // reached codegen as a SIGSEGV at the interface dispatch
    // (measured, identical to #4302's signature).
    // fix #9956 (§14.5 phase 1 + §22.6, v0.361): `inferredSubst` is the
    // METHOD's own type-parameter → concrete-TypeRef binding for the type
    // arguments INFERRED from this call's arguments (§14.5 phase 1), built
    // by `typeCall` and threaded into `checkArgsAgainstParams` so the
    // per-argument §5.1 assignability check runs against the SUBSTITUTED
    // parameter type — §14.5 phase 1: "Conversions get their say
    // afterward, argument by argument, at the §22.6 applicability check
    // against the substituted signature"; §22.6 step 3: "Applicability
    // over the (substituted) signatures". Without it a type parameter
    // that appears only INSIDE a function-typed parameter slot
    // (`Reverse<T>(cmp: (T, T) -> int)`) reached the check unsubstituted,
    // so the argument was compared against the unsubstituted `(T, T) -> int`
    // and drew a spurious "not implicitly convertible to the target type
    // (§5.1)" at the CALL SITE — before the call-bounded (§28.14)
    // diagnostics the same program really has.
    //
    // fix #10112 (§14.2 *Type-parameter bounds*, v0.361): `constraintBound` is
    // the §14.2 BOUND the callee came from — the instantiation its member's
    // signature is read at. A type parameter may be bounded by the SAME
    // generic interface at TWO arguments (`where E: IA<int>, IA<string>`), so
    // the DECLARATION alone cannot say which instantiation the formal is read
    // at; the bound does. Threaded into `checkArgsAgainstParams`, which
    // substitutes the constraint's own arguments for the member's owning
    // type's parameters at THAT bound.
    void checkCallArity(
        const ast::CallExpr& ce, MethodSymbol* ms,
        const std::unordered_map<std::string_view, TypeRef*>* explicitSubst =
            nullptr,
        const std::unordered_map<std::string_view, TypeRef*>* inferredSubst =
            nullptr,
        // fix #10112 (§14.2 *Type-parameter bounds*, v0.361): the §14.2 bound
        // the chosen overload came from — the instantiation its member is
        // read at. Null when the overload did not come from a bound.
        const TypeRef* constraintBound = nullptr);

    // §2.2 / §2.5 / §2.6 step 3 (issue #328 inc 3): type-check a call to an
    // IMPORTED method (no ast::MethodDecl) against its reconstructed
    // ParameterSymbol signature — argument count + per-argument assignability.
    //
    // fix #10807 (§14.5 phase 1, §22.6 step 3, §2.8.2 clause 1, v0.363): the
    // IMPORTED channel's INFERRED type-argument substitution — the sibling of
    // the local channel's `inferredSubst` (the #9956 publication). The
    // per-argument §5.1 check runs against the SUBSTITUTED signature
    // (§14.5 phase 1: "the §22.6 applicability check against the substituted
    // signature"; §22.6 step 3), so the imported formal's type carries this
    // call's inference before `checkAssignable` judges the argument against
    // it. Null when the call inferred nothing.
    void checkImportedCallArity(
        const ast::CallExpr& ce, MethodSymbol* ms,
        const std::unordered_map<std::string_view, TypeRef*>* inferredSubst =
            nullptr);

    // §22.5 argument-to-parameter binding. Maps a call's argument list
    // (positional, then named) onto a parameter list:
    //   - positional arguments fill parameters in order;
    //   - a named argument `name := expr` fills the parameter named `name`;
    //   - "named arguments may appear in any order after positional
    //     arguments" — a positional argument that follows a named one is an
    //     error;
    //   - an unknown parameter name, a parameter bound twice (positionally
    //     then by name, or by two named args), and a required (non-default)
    //     parameter left unfilled are each errors.
    // When `emit` is true the diagnostics above are reported (with `loc` /
    // `calleeDesc`); when false the routine is silent (used to test a
    // candidate's applicability during §22.6 overload resolution).
    struct BindResult {
        bool ok = false;            // binding succeeded with no violations
        // paramToArg[p] = index into `args` filling parameter p, or -1 when
        // the parameter takes its default (valid only when `ok`).
        std::vector<int> paramToArg;
        // fix #7233 (§22.5, §22.6, v0.377): WHY the binding failed. The
        // shared binder reports five distinct violations, and a caller that
        // has to REPLACE the report (the built-in constructor's TRUE-REASON
        // probe) must know which one it is looking at: only the
        // `UnknownName` failure can be a FALSE sentence — the name may be a
        // parameter of a declared form of a DIFFERENT arity, which the
        // arity filter kept out of the candidate set.
        enum class Reason {
            None,
            PositionalAfterNamed,
            TooManyArguments,
            UnknownName,
            BoundTwice,
            MissingRequired,
        };
        Reason reason = Reason::None;
        // The parameter the failure names — the unknown name (`UnknownName`),
        // the twice-bound parameter (`BoundTwice`) or the unbound required
        // parameter (`MissingRequired`).
        std::string reasonParam;
    };
    // fix #11481 (§15.4 / §2.8.3 rule 4 / §22.10, v0.377): the same §15.4
    // collection-literal question for a PRIMARY parameter list, asked at the
    // two sites that bind one besides `new T(...)` — the `base(...)` chain and
    // the inheritance clause (§22.10: the clause "replaces an explicit
    // `base(...)` call"). `fields` is the primary parameter list, `b` the
    // §22.5 binding of the call's arguments to it, `args` the call's
    // arguments.
    void checkPrimaryListLiteralTargets(
        const std::vector<const Symbol*>& fields, const BindResult& b,
        const std::vector<ast::CallArgument>& args);
    // The same question for an inheritance clause that binds an EXPLICIT base
    // constructor (`cs`), the other arm of the clause's §22.5 binding.
    void checkClauseCtorLiteralTargets(
        const ConstructorSymbol* cs, const BindResult& b,
        const std::vector<ast::CallArgument>& args);
    // fix #3178 / #3173 (§22.5 / §2.5, v0.254): the binder takes a
    // `sema::FormalsView`, so the SAME rule and the SAME five diagnostic
    // strings serve a locally declared formal list and an IMPORTED callee's
    // reconstructed `ParameterSymbol` list. The `std::vector<ast::Param>`
    // overload is kept for the many callers that already hold one — it just
    // wraps `FormalsView::of`.
    BindResult bindArgsToParams(sema::FormalsView params,
                               const std::vector<ast::CallArgument>& args,
                               SourceLocation loc,
                               const std::string& calleeDesc, bool emit);
    // fix #3583 (§22.8 step 0 / §22.10 / §22.5, v0.286): publish the §22.5
    // binding of a convenience constructor's `this(...)` chain arguments to
    // its class's PRIMARY constructor parameter list, so codegen's single
    // §22.8-step-0 body serves the chain site as well as the `new` site. See
    // the definition in ExprTypecheck_Calls.cpp.
    void publishPrimaryCtorChainBinding(const ast::ConstructorDecl& cd);
    // narrow #4791 (§12.8 / §22.5 / §22.6 / §22.10, v0.307): decide a
    // `this(...)` chain call the resolver's arity-only self-chain check
    // (#3793) deferred because a named argument names no parameter of the
    // containing constructor (`deferredNamedThisChain`, SymbolCollection.cpp).
    // Accepts only when exactly one OTHER constructor of the type binds the
    // call by §22.5 name binding, that one is §22.6-applicable to the typed
    // arguments, and its own chain edges cannot lead back to `cd`; rejects
    // with a specific diagnostic otherwise. See the definition in
    // ExprTypecheck_Calls.cpp.
    void checkDeferredNamedThisChain(const ast::ConstructorDecl& cd);
    // fix #5151 (§12.8 / Appendix C.5, v0.309): a general cycle walk over the
    // RESOLVED `this(...)` chain graph of `t`'s own (local, non-static)
    // constructors, run once per type after every member has been
    // typechecked. Replaces the resolver's #3793 arity-only self-chain check
    // (which exempted every type with a primary constructor list) and
    // generalizes it to a cycle of any length among body constructors,
    // disambiguated by §22.6 applicability when more than one candidate
    // structurally binds a hop. See the definition in ExprTypecheck_Calls.cpp.
    void checkConstructorChainCycles(TypeSymbol* t);
    // fix #4905 (§22.3 / §22.5 / §22.6, v0.307): the §22.3 call-site
    // `ref`/`out` rule at a `this(...)` / `base(...)` chain call — reports a
    // mismatch only when no candidate constructor binding the call accepts
    // its modifiers. See the definition in ExprTypecheck_Calls.cpp.
    void checkChainRefOutModifiers(const ast::ConstructorDecl& cd);
    // fix #4824 (§22.5 / §22.6 / §12.8, v0.307): reject a `this(...)` /
    // `base(...)` chain call that NO candidate constructor of the target
    // type §22.5-binds (an unbound required parameter, an unknown name, too
    // many arguments). See the definition in ExprTypecheck_Calls.cpp.
    void checkChainCallBinding(const ast::ConstructorDecl& cd);
    // The four checks of the chain call that begins `cd`. They run in the
    // scope of the call: the ranking types a lambda argument at each candidate
    // (§22.6) and reads what §7.4 has narrowed.
    void checkConstructorChain(const ast::ConstructorDecl& cd);
    // The constructor whose chain call `runMethodBody` checks after the first
    // statement.
    const ast::ConstructorDecl* uncheckedChain_ = nullptr;
    // fix #4854 (§12.8 / §22.5 / §22.6 / §5.1, v0.307): the §5.1 / §22.6
    // applicability of a chain call that `binders` (explicit constructors of
    // `target`) §22.5-bind — `checkArgsAgainstParams` for one candidate,
    // `resolveOverload` for several.
    // See the definition in ExprTypecheck_Calls.cpp.
    //
    // fix #11357 (§14.1 / §5.1 / §12.8, v0.376): `instantiation` is the
    // BASE class's instantiation AT THIS SITE (`TypeSymbol::baseTypeRefs`,
    // parallel to `baseTypes`), for a `base(...)` chain call into a generic
    // base. The base's own formal types are written in terms
    // of the BASE's type parameters, so they are read at this site's
    // arguments (§14.1) — the substitution the §5.1 check needs, and the
    // reason the call was not checked at all before this fix.
    // It is `baseInstantiationAt`'s answer; null where the site records none.
    static const TypeRef* baseInstantiationAt(const TypeSymbol& derived,
                                              const TypeSymbol& base);
    //
    // fix #11104 (§22.6 / §22.10, v0.377): `args` belongs to a chain call, an
    // inheritance clause or a `new` of an imported type. A null entry of
    // `binders` is the target's primary constructor. `callName` ("this",
    // "base", "new K") cites a candidate. The constructor of the call is
    // recorded on the SemaContext under `&args` for codegen. False when no
    // binder takes the arguments' `ref`/`out` modifiers; nothing is reported.
    bool resolveConstructorCall(
        const std::vector<ast::CallArgument>& args, SourceLocation loc,
        const TypeSymbol& target,
        const std::vector<ConstructorSymbol*>& binders,
        const std::string& desc, const std::string& callName,
        const TypeRef* instantiation);
    // §22.6, §5.1: runs `check`, the assignment check of the arguments against
    // the selected constructor. `formals` are its parameter types in argument
    // order. The ranking reads what the standard library declares for its own
    // types (`TimeoutException` is an `IFailure`), and the assignment check
    // does not: its error is dropped for an argument that the ranking admitted.
    void checkRankedArguments(const std::vector<ast::CallArgument>& args,
                              const std::vector<const TypeRef*>& formals,
                              const std::function<void()>& check);
    // §22.3, §22.6: may `a` bind a formal with this modifier and type? The
    // modifiers agree, and a `ref` or `out` argument has the formal's type.
    bool refOutArgumentApplies(const ast::CallArgument& a,
                               std::string_view formalModifier,
                               const TypeRef* formal);
    // fix #4484 (§22.5 / §22.8 step 0 / §22.10, v0.306): the `base(...)` twin
    // of the above — the §22.5 binding of a derived constructor's leading
    // `base(...)` arguments to the BASE class's primary-constructor parameter
    // list, read by codegen's `prePopulateBasePositionalFields`. Called only
    // from `publishPrimaryCtorChainBinding`, which owns the chain-call
    // recognition both arms share. Since #4496 the binder runs with
    // `emit=true`, so this also CHECKS the call; since #4519 a ZERO-argument
    // `base()` reaches it too (§12.8's "requires the base class to have a
    // parameterless constructor"). See the definition in
    // ExprTypecheck_Calls.cpp.
    void publishBaseChainPrimaryBinding(const ast::CallExpr& chain);
    // fix #4549 (§12.8 / §22.5 / §22.7 / §22.10, v0.306): §12.8's
    // "which requires the base class to have a parameterless constructor",
    // as ONE predicate read by BOTH spellings of the same call — the
    // IMPLICIT chain (`visitTopDecl`) and the explicit zero-argument
    // `base()` (`publishBaseChainPrimaryBinding`). The two cannot drift
    // because there is one body; see the definition in
    // ExprTypecheck_Calls.cpp for what "parameterless" means for each of
    // the three constructor forms a class can carry.
    bool baseHasParameterlessConstructor(const TypeSymbol* base,
                                         SourceLocation loc);
    // fix #4549: the two spellings' diagnostics, reported from the two call
    // sites above. `implicitSpelling` picks the remedy §12.8 names for the
    // inserted chain ("otherwise the chain must be explicit") over the one
    // an explicit `base()` admits (supply the arguments); the predicate and
    // the sentence naming the defect are shared.
    void reportNoParameterlessBaseCtor(const TypeSymbol* base,
                                       SourceLocation loc,
                                       bool implicitSpelling);
    BindResult bindArgsToParams(const std::vector<ast::Param>& params,
                               const std::vector<ast::CallArgument>& args,
                               SourceLocation loc,
                               const std::string& calleeDesc, bool emit) {
        return bindArgsToParams(sema::FormalsView::of(params), args, loc,
                                calleeDesc, emit);
    }

    // fix #3424 / #3425 (§22.5, v0.283): the winning candidate of a built-in
    // callee's overload-aware parameter-name lookup — the names the call bound
    // against, and the binding itself.
    struct BuiltinBind {
        std::vector<std::string_view> names;   // the DECLARED parameter list
        BindResult bind;
    };
    // Run the SHARED §22.5 binder over the registry's CANDIDATE parameter-name
    // lists for a built-in callee (`common::builtinParamNameCandidates` /
    // `common::builtinCtorParamNameCandidates`) and return the first candidate
    // that binds. A built-in has no overload set sema can resolve against, so
    // "the call is valid if it binds against ANY declared overload's names" is
    // the strongest statement available — and it is sound for the identity
    // bindings the built-in call sites admit, because a call whose written
    // names match one overload's declaration order lowers positionally to
    // exactly that overload.
    //
    // On failure a diagnostic is reported and `false` is returned: the SHARED
    // binder's own wording when there is one candidate (so a built-in callee's
    // unknown name, double bind, positional-after-named and missing-required
    // read identically to a user-declared callee's), and a candidate-listing
    // message when there are several, because the shared binder can only name
    // one of them. Shared by the member (#3398) and constructor (#3425) paths
    // so the candidate rule has exactly one spelling.
    // per §22.5, fix #3424 / #3425
    //
    // fix #7233 (§22.5, §22.6, v0.377): `emit=false` binds SILENTLY — no
    // diagnostic is drawn — and the reason the bind failed is recorded in
    // `out.bind` either way. The built-in constructor's TRUE-REASON probe
    // needs that: it has to decide whether the shared binder's "has no
    // parameter named `X`" sentence is FALSE (X is a parameter of a declared
    // form of a DIFFERENT arity, which the arity filter kept out of the
    // candidate set) BEFORE the sentence is drawn.
    bool bindBuiltinCandidates(
        const std::vector<common::BuiltinFormals>& cands,
        const std::vector<ast::CallArgument>& args, SourceLocation loc,
        const std::string& desc, BuiltinBind& out, bool emit = true);

    // fix #3425 (§22.5 / §17.7 "The `new` operator", v0.283): the `new T(...)`
    // twin of #3398's `checkBuiltinNamedArgs`.
    //
    // The hole this closes. A built-in type's constructors are arms of
    // codegen's `lowerNew`, not `ConstructorSymbol`s sema can see (the same
    // observation `checkBuiltinClosedConstructorSurface` above is built on),
    // so no binder ever ran over a built-in `new` and the argument NAME was
    // discarded outright: every argument bound POSITIONALLY and any name was
    // accepted. MEASURED on ef339fa: `new StringBuilder(zzznotaparam := "ab")`
    // compiled and ran, and `new Array<int>(fill := 7, size := 3)` — whose two
    // arguments are distinguishable — printed `Count`=7 and `[0]`=3, i.e. it
    // constructed `Array<int>(7, 3)` where §22.5 requires `Array<int>(3, 7)`.
    // That is a silent wrong VALUE (and a wrong allocation size), not only a
    // missing rejection, so #3425's own "severity: lower than #3398's,
    // because the common built-in constructors take one parameter" understates
    // it: `Array<T>(size, fill)`, `Semaphore(initialCount, maxCount)`,
    // `Dictionary<K,V>(capacity, comparer)`, `FileStream(path, mode, access)`
    // and `DateTime(year, month, day)` all take two or more.
    //
    // The rule applied is `bindArgsToParams`'s — the SAME binder the member,
    // user and imported paths run — over the registry's declared constructor
    // names, so the four §22.5 violations draw the user path's wording. The
    // two implementation-limitation rejections #3398 states for members hold
    // here for the same reasons: a head the registry carries no constructor
    // names for is rejected (rejecting an unknown name needs a COMPLETE list),
    // and a binding that is not the identity permutation is rejected wherever
    // codegen lowers the constructor by `ne.args[i]` POSITION
    // (`common::isBuiltinCtorLoweredByName` names the two heads whose
    // `lowerNew` arm does bind by name, #3098). Lifting the reorder is #3423's
    // codegen work, of which this is the `new`-expression half.
    //
    // `head` is the resolved built-in type name, already established as NOT a
    // user type by the caller. // per §22.5 / §17.7, fix #3425
    //
    // fix #6824 (§22.5, §22.6, v0.376): the check reads the ARGUMENT LIST
    // and the SITE node, so the `new` site and the `base(...)` chain site of a
    // built-in constructor share ONE body. `site` is the node the §22.5
    // binding is PUBLISHED on (`SemaContext::setBuiltinCallBinding`), so
    // codegen can read it back at either site.
    //
    // fix #7233 (§22.5, §22.10, v0.377): the §22.10 INHERITANCE-CLAUSE site
    // of a built-in exception base joins them, and a clause has no `ast::Expr`
    // node to key the binding on — its arguments are a bare
    // `std::vector<ast::CallArgument>`. `clauseSite` is that vector: when it
    // is non-null the §22.5 binding is published through the CLAUSE channel
    // (`SemaContext::setInheritanceClauseBinding`, the same channel the
    // USER-base clause site uses), and `site` is ignored. Exactly one of the
    // two is non-null at every call site.
    void checkBuiltinCtorNamedArgs(
        const std::vector<ast::CallArgument>& args, const SourceLocation& loc,
        const std::string& head, const ast::Expr* site,
        const std::vector<ast::CallArgument>* clauseSite = nullptr);
    // fix #6782 (§7, §7.3, v0.340): the positional twin of the member check
    // below, for the declared non-nullable parameters of `head`. The check
    // reads the ARGUMENT LIST, so the `new` site and the `base(...)` chain
    // site of a built-in constructor share ONE body (fix #6824).
    void checkBuiltinNullableCtorArgs(
        const std::vector<ast::CallArgument>& args, const std::string& head);
    // fix #7820 (§5.1, §22.6, v0.350): the argument TYPES of a built-in
    // constructor against the declared parameter types in the registry rows.
    //
    // fix #6824 (§22.5, §22.6, v0.376): the check reads the ARGUMENT LIST
    // and the TARGET type, so the `new` site and the `base(...)` chain site of
    // a built-in constructor share ONE body.
    void checkBuiltinCtorArgTypes(
        const std::vector<ast::CallArgument>& args, const SourceLocation& loc,
        const std::string& head, const TypeRef* target);
    // fix #6824 (§22.6, §31.4, v0.376): the CLOSED CONSTRUCTOR SURFACE of a
    // built-in exception type (§17.7, §31.4) — the declared forms of the
    // head, and the refusal of an argument list that matches none of them.
    // The check reads the ARGUMENT LIST, so the `new` site and the `base(...)`
    // chain site of a built-in exception share ONE body.
    //
    // `what` names the site in the diagnostic ("`new Exception(...)`" at the
    // `new` site, "`base(...)`" at the chain site). Returns TRUE when the
    // argument list matches no declared form (the diagnostic has been
    // reported).
    bool checkBuiltinExceptionCtorSurface(
        const std::vector<ast::CallArgument>& args, const SourceLocation& loc,
        const std::string& head, const std::string& what);

    // §5.1: is a value of static type `from` implicitly convertible to
    // `to`? Identity is NOT counted here (that is the "exact" relation,
    // tested with typeRefEqual); this returns true only for a non-trivial
    // §5.1 conversion: numeric/char widening, non-nullable reference →
    // nullable, or subtype → supertype. Conservative: returns false for
    // type pairs the lattice can't yet judge, so a candidate is treated as
    // inapplicable rather than spuriously applicable.
    bool implicitlyConvertible(const TypeRef* from, const TypeRef* to);

    // §22.6 per-argument match classification against a parameter type.
    enum class ArgMatch { NotApplicable, Convert, Exact };
    ArgMatch classifyArg(const TypeRef* argTy, const TypeRef* paramTy);

    // fix #6217 (§25.2 "A derived-typed operand satisfies a base-typed
    // parameter by the ordinary argument rules", §5.1 reference conversions,
    // v0.339): grade a NAMED operand `at` against a NAMED operator parameter
    // `pt` — Exact, Convert, or NotApplicable — with the conversion check an
    // ordinary call `F(p: pt)` applies to its argument (`checkAssignable`,
    // run silently), so an operator and a call agree on the pair. Shared by
    // findBinaryOperator and the compound-assignment Named-target search.
    // `opTypeParams` are the operator's declaring type's generic parameter
    // names: a parameter mentioning one is left to `genericArgsConsistent`'s
    // unification (the pre-#6217 declaration-pointer grade).
    ArgMatch operatorNamedOperandMatch(
        TypeRef* at, TypeRef* pt,
        const std::unordered_set<std::string_view>& opTypeParams);
    // fix #6217: does `checkAssignable(from, to)` admit the conversion? Run
    // with no source expression and with every diagnostic it reports
    // discarded, so the probe has no effect on the program's diagnostics.
    bool conversionAdmittedQuietly(TypeRef* from, TypeRef* to,
                                   SourceLocation loc);
    // fix #6998 review (§16.3, §5.1, v0.340): the source expression whose
    // `Range<T>` -> `IEnumerable<T>` conversion `checkAssignable` may admit,
    // because its position gives codegen's owning enumerator frame a
    // disposal edge: a local declaration's initializer, a method/constructor
    // argument, a returned value (method or lambda; not `async`). Keyed on
    // the expression itself, so a nested check (a lambda body, a
    // conditional's leaves) never inherits the admission. Every other
    // position rejects the conversion, naming #7029. Set only through
    // `RangeIEnumSite`, which restores the previous value.
    const ast::Expr* rangeIEnumSiteExpr_ = nullptr;
    // narrow #7792 fix-forward (stdlib §1 *Extensibility*, §7.4, v0.355): a
    // user subclass of the built-in `TextWriter` has no representation in a
    // `TextWriter` location (one is the i32 descriptor of a standard stream,
    // the other an object pointer), so `checkAssignable` rejects the
    // conversion. ONE position is admitted: the initializer of a local
    // declared `TextWriter` / `TextWriter?` (`var t: TextWriter := w;`). That
    // local's slot takes the initializer's own lowering (the object pointer),
    // so the uses that read it as an object (`is` / `as`, `=` / `<>`, a
    // conversion to `Object`, an interpolation hole, `Console.Write(Line)`)
    // are correct. Every other use of the local would treat the pointer as a
    // descriptor, and is rejected by `checkTextWriterSubclassLocalReads` at the
    // end of `run`.
    //
    // `textWriterSubclassLocalInit_`: the initializer being checked (keyed on
    // the expression, so a conditional's leaves never inherit it).
    // `textWriterSubclassLocals_`: each such local and its subclass's name.
    // `textWriterSubclassReadOk_`: the reads of one found in an admitted
    // position. `textWriterSubclassReadDenied_`: the reads converted to a
    // non-`Object` type, rejected even when another visit admitted them.
    const ast::Expr* textWriterSubclassLocalInit_ = nullptr;
    std::unordered_map<const LocalSymbol*, std::string> textWriterSubclassLocals_;
    std::unordered_set<const ast::Expr*> textWriterSubclassReadOk_;
    std::unordered_set<const ast::Expr*> textWriterSubclassReadDenied_;
    // The subclass name when `e` is a bare read of such a local, else null.
    const std::string* textWriterSubclassLocalRead(const ast::Expr* e) const;
    // Admits `e` when it is such a read (a no-op otherwise).
    void admitTextWriterSubclassLocalRead(const ast::Expr* e) {
        if (textWriterSubclassLocalRead(e)) textWriterSubclassReadOk_.insert(e);
    }
    // The admitted positions of `e`'s operands (`=` / `<>`, `is` / `as`, an
    // interpolation hole). Called from visitExpr once `e` is typed.
    void admitTextWriterSubclassOperandReads(const ast::Expr& e);
    void checkTextWriterSubclassLocalReads();
    // narrow #7792 second fix-forward (stdlib §7.4, v0.355): such a local
    // declared `TextWriter?` keeps the object in the {i8, i32} nullable
    // carrier of a descriptor, so only its presence flag is sound. Its reads
    // are admitted only as an operand of `= null` / `<> null`
    // (`textWriterSubclassNullTestOk_`); every other read is rejected.
    std::unordered_set<const LocalSymbol*> textWriterSubclassNullableLocals_;
    std::unordered_set<const ast::Expr*> textWriterSubclassNullTestOk_;
    // narrow #7792 second fix-forward: a type test or cast (`is`, `is not`,
    // `as`, a typed `case` binding) whose target is the built-in `TextWriter`,
    // or whose operand is a built-in `TextWriter` value, is a located compile
    // error (see the definition). `form` names the construct in the message.
    void checkTextWriterTypeTest(const TypeRef* operandTy,
                                 const ast::Expr* operand,
                                 const TypeRef* target, const char* form,
                                 SourceLocation loc);
    struct RangeIEnumSite {
        const ast::Expr*& slot;
        const ast::Expr* saved;
        RangeIEnumSite(ExprTC& tc, const ast::Expr* admitted)
            : slot(tc.rangeIEnumSiteExpr_), saved(tc.rangeIEnumSiteExpr_) {
            slot = admitted;
        }
        ~RangeIEnumSite() { slot = saved; }
    };
    // True while checkArgsAgainstParams binds a record's positional FIELDS
    // or a choice case's PAYLOAD: those arguments are stored in the value,
    // not borrowed for a call, so they do not admit the conversion.
    bool rangeIEnumArgsAreFieldStores_ = false;
    // `checkAssignable` at a position that admits `Range<T>` ->
    // `IEnumerable<T>` (see `rangeIEnumSiteExpr_`).
    void checkAssignableRangeSite(
        TypeRef* from, TypeRef* to, SourceLocation loc,
        const std::string& what, const ast::Expr* fromExpr = nullptr,
        const std::unordered_set<std::string_view>* freeTypeParamNames =
            nullptr) {
        RangeIEnumSite site(*this, fromExpr);
        checkAssignable(from, to, loc, what, fromExpr, freeTypeParamNames);
    }
    // fix #6005 / #6217 (§5.1, §22.6): may a NAMED operand `at` take an
    // `Object` operator parameter `pt`? Shared by both operator searches.
    bool operatorOperandReachesObject(TypeRef* at, TypeRef* pt);

    // §22.6 type-based overload resolution over a set of candidate
    // callables sharing the call's arity and binding all-positional.
    enum class OverloadOutcome {
        Resolved,     // a unique winner: `winnerIndex` is set.
        Ambiguous,    // diagnostic emitted (candidates cited); no winner.
        Unreachable,  // diagnostic emitted (none cited); no winner.
        Undecidable   // could not judge (unresolved arg/param types): the
                      // caller should fall back to arity-based selection.
    };
    struct OverloadResult {
        OverloadOutcome outcome = OverloadOutcome::Undecidable;
        std::size_t winnerIndex = 0;  // valid only when Resolved
        // applicable[c] is true when candidate c's arguments were found
        // applicable by classifyArg (per §22.6 step 1, NotApplicable removes
        // the candidate). Used by the caller to avoid arityFallback selecting
        // an overload whose classifyArg result was NotApplicable.
        std::vector<bool> applicable;
    };
    enum class LambdaCellGrade { Unknown, NotApplicable, Convert, Exact };

    // `paramTypes[i]` holds candidate i's ordered parameter TypeRefs (each
    // may be null when unresolved). `argTypes` holds the call's positional
    // argument static types (null when unresolved). `fillsDefault[i]` is
    // true when candidate i's §22.5 binding left one or more of its
    // parameters to be filled by their declared defaults — used by §22.6's
    // defaulted-arity tie-break (v0.181): a candidate applicable without
    // filling any default is preferred over one that fills one or more,
    // provided it is better-or-equal at every supplied-argument position.
    // Emits the ambiguous / unreachable diagnostic itself when applicable.
    // `candNames` supplies a display string per candidate for the
    // ambiguous-case citation. `extraNote` (default empty), when non-empty,
    // is appended verbatim to an emitted diagnostic's message — used by
    // member-access call sites to carry the §26.5 step 1 name-blocked-
    // extension note (see extensionNameBlockedNote); callers outside the
    // member-access path (e.g. `new T(...)` constructor overloads) pass the
    // default and get no such suffix. `isGeneric[i]` (fix #5101, §22.6
    // "Generic candidates", v0.307; default empty) is true when candidate i
    // is a generic method — consulted only for the final non-generic-vs-
    // generic tie-break, the last comparison before ambiguity; an empty
    // vector (every call site outside method-call resolution — constructors
    // are never generic, §14.5's "Scope" paragraph) disables the branch
    // entirely and changes nothing for those callers.
    OverloadResult resolveOverload(
        const std::vector<std::vector<const TypeRef*>>& paramTypes,
        const std::vector<const TypeRef*>& argTypes,
        const std::vector<bool>& fillsDefault,
        const std::vector<std::string>& candNames, SourceLocation loc,
        const std::string& calleeDesc,
        const std::string& extraNote = std::string(),
        const std::vector<const ast::Expr*>& argExprs =
            std::vector<const ast::Expr*>(),
        const std::vector<bool>& isGeneric = std::vector<bool>(),
        const std::vector<bool>& inferenceFailed = std::vector<bool>(),
        bool gradeLambdaArgs = false,
        const std::vector<bool>& refOutCol = std::vector<bool>(),
        // fix #10604 fix-forward (§22.6 *Lambda-literal arguments*, v0.363):
        // `neutralLambdaCols` makes a LAMBDA-LITERAL argument column decide
        // NOTHING. §22.6 judges that column by the lambda's INFERRED RETURN
        // TYPE, per candidate — and the pre-resolution visit typed the lambda
        // against ONE member of the overload set, so the recorded type is that
        // member's and no other candidate's. A column read from it would
        // NARROW the candidate set (a candidate whose slot differs from the
        // recorded row would be ruled out), which is what pinned the
        // resolution to the first-declared candidate. The column is therefore
        // a TIE for every candidate, and the §22.6 tie-breaks (the ranking on
        // the other columns, the defaulted-arity tie-break, the non-generic
        // preference) decide — the same answer in every declaration order.
        bool neutralLambdaCols = false,
        // fix #10604 fix-forward (§22.6 *Lambda-literal arguments*, §14.5
        // *Function-typed arguments, left to right*, v0.363): the LAMBDA
        // column's grade PER CANDIDATE, computed by the resolution's §14.5
        // phase-2 pass (the lambda typed at each candidate's own row). When
        // it is present the grid reads the grade from it instead of from
        // the recorded (ONE member's) lambda type — the recorded type is
        // that member's and no other candidate's, so reading it for every
        // candidate is what narrowed the candidate set and made the
        // resolution answer in DECLARATION ORDER.
        const std::vector<std::vector<LambdaCellGrade>>* lambdaGrades =
            nullptr);
    // fix #6593 (a) (§22.6 *The argument's static type*, v0.361): the type
    // overload resolution grades a BY-VALUE argument at. "The argument's
    // static type is its type at the call: a read of a binding §7.4 has
    // narrowed non-null is of its non-nullable type" — so a narrowed read
    // of a nullable binding answers a non-nullable COPY of `declared` (the
    // recorded type itself is never rewritten); every other argument
    // answers `declared`. A `ref`/`out` argument, which "names the
    // binding's declared location instead", is never routed here: each
    // caller tests the argument's modifier and keeps `declared`.
    // The narrowed-read predicate is the one `unifyArgSubst`'s §14.5
    // binding uses (#10499), so a candidate is graded at the type its
    // inference binds.
    const TypeRef* argStaticTypeForOverload(const ast::Expr* e,
                                            const TypeRef* declared);
    // fix #6642 (§22.6 *Lambda-literal arguments* / *Parameter count at a
    // function-typed position*, v0.359): the grade of a lambda-literal
    // argument `lam` at a candidate's formal `slot`, for `resolveOverload`'s
    // grid when the caller passes `gradeLambdaArgs` (the constructor
    // overload path). `Unknown` is any cell the rule's inputs do not decide
    // here (an unannotated or destructured lambda parameter, an `async`
    // lambda, a non-function or generic slot, a return type the grid cannot
    // judge): one on a candidate that is otherwise applicable leaves the
    // whole call `Undecidable`, exactly as before the column was graded. A
    // `constructorCall` judges more pairs of types (#11104); a method call
    // types the lambda at each candidate instead (#10604).
    LambdaCellGrade gradeLambdaLiteralCell(const ast::LambdaExpr& lam,
                                           const TypeRef* slot,
                                           bool constructorCall = false);
    // §22.6 *Lambda-literal arguments*: the grades of the lambda arguments of a
    // constructor call, per candidate. A lambda with an unannotated parameter is
    // typed at each candidate's parameter type (§27.4). `retypeAt(c)` types it at
    // the selected one. Runs in the scope of the call.
    struct ConstructorLambdaGrades {
        std::vector<std::vector<LambdaCellGrade>> grades;
        std::function<void(std::size_t)> retypeAt;
    };
    ConstructorLambdaGrades gradeConstructorLambdas(
        const std::vector<const ast::Expr*>& args,
        const std::vector<std::vector<const TypeRef*>>& paramTypes);
    // The grade of an argument at one candidate's parameter (§22.6 *Implicit
    // conversions and tie-breaking*). The values are ordered, so that the grade
    // of a collection literal is the lowest grade of its elements. Two types
    // always have a grade: §5.1's list is closed, so a pair no rule of it
    // relates is `NotApplicable`. `Unknown` is left for what has no type to
    // ask about (an expression whose type is missing or already in error, a
    // lambda `gradeLambdaLiteralCell` leaves open) and for a generic
    // candidate's own conversions: it is neither an admission nor a refusal.
    enum class CellGrade { NotApplicable, Unknown, Convert, Exact };
    // The one grader of an expression, for an argument and for an element of a
    // collection literal. `arg` may be null: `argTy` is then graded alone.
    CellGrade gradeArgumentCell(const ast::Expr* arg, const TypeRef* argTy,
                                const TypeRef* paramTy, bool isRefOut,
                                bool isGenericCandidate);
    static bool classifyArgDecides(const TypeRef* t);
    const TypeRef* underLibraryName(const TypeRef* t);
    CellGrade gradeTypeCell(const TypeRef* from, const TypeRef* to,
                            bool isGenericCandidate);
    // The grade the declared-supertype relation gives a pair of named types;
    // `Unknown` where it does not decide the pair (§5.1, §12.9, §14.2).
    CellGrade gradeDeclaredSupertype(const TypeRef* from, const TypeRef* to,
                                     bool isGenericCandidate);
    // The grade of an argument of function type. §22.6 *Method-reference
    // arguments*: a reference is formed per candidate and bridges any §5.1
    // conversion at a slot (§27.6); an overloaded one that was not `formed` at
    // `to` is inapplicable there. Another function value converts by the
    // variance of §27.1.1 alone.
    CellGrade gradeFunctionCell(const ast::Expr* arg, const TypeRef* from,
                                const TypeRef* to, bool formed,
                                bool isGenericCandidate);
    // fix #10611, #10652 (§22.6 *Collection-literal arguments*, v0.368): the
    // grade of a collection literal, decided by its elements.
    CellGrade gradeCollectionLiteralCell(const ast::CollectionLiteralExpr& cl,
                                         const TypeRef* slot);
    CellGrade gradeCollectionLiteralElements(
        const std::vector<std::unique_ptr<ast::Expr>>& elements,
        const TypeRef* elemTy);

    // §22.6 method-overload resolution. Given the initially-resolved
    // MethodSymbol for a call and the call site, returns the MethodSymbol
    // the call resolves to: applies type-based §22.6 selection when the
    // name has multiple same-arity, all-positional candidates and arg/param
    // types are decidable; otherwise falls back to arity-based first-wins
    // (preserving the prior behavior on named-arg / modifier / undecidable
    // calls). Emits the ambiguous / unreachable diagnostics itself.
    MethodSymbol* resolveMethodOverload(MethodSymbol* initial,
                                        const ast::CallExpr& ce,
                                        const TypeRef** outBound = nullptr);

    // fix #6243 / #6258 (§22.6 *Lambda-literal arguments*, §27.3, v0.339):
    // is the argument `arg` a procedure-bodied lambda LITERAL (a non-async
    // block body whose recorded type returns `()`, i.e. §27.3 classified it
    // a procedure lambda) and `paramTy` a function type whose return slot is
    // a concrete value type (primitive or declared type)? Then the candidate
    // owning `paramTy` is certainly INAPPLICABLE at that position: the
    // lambda's inferred return type `()` neither equals nor implicitly
    // converts to the slot. A generic-parameter slot is not concrete and is
    // never judged here (it may bind under §14.5 phase 2).
    bool procedureLambdaInapplicableAt(const ast::Expr* arg,
                                       const TypeRef* paramTy);
    // The formal type `pt` of `cand` at a call whose receiver expression is
    // `recvTarget` (null: unqualified), substituted the way the
    // single-candidate argument check does (receiver arguments, constraint
    // receiver, interface chain; the method's own type parameters excluded).
    //
    // fix #10112 (§14.2 *Type-parameter bounds* / §22.6, v0.361): `bound` is
    // the §14.2 BOUND the candidate came from (null: the first bound whose
    // declaration is the candidate's owner). A type parameter bounded by the
    // SAME generic interface at TWO arguments (`where E: IA<int>, IA<string>`)
    // has two bounds with the SAME declaration and two DIFFERENT
    // instantiations, so the declaration alone does not say which
    // instantiation a member is read at — the bound does.
    const TypeRef* formalTypeAtReceiver(const TypeRef* pt, MethodSymbol* cand,
                                        const ast::Expr* recvTarget,
                                        const TypeRef* bound = nullptr);
    // fix #10426 (§27.6 / §14.1, v0.361): the member's own signature read at
    // the RECEIVER's instantiation — the DECLARING TYPE's type parameters
    // substituted for the receiver's type arguments (a concrete receiver), for
    // the bound's own type arguments (a bare type-parameter receiver, §14.2),
    // or for the ancestor interface's arguments (an interface receiver whose
    // declaration is not the member's declaring type). The method's OWN type
    // parameters are excluded: they are bound by the reference's type-argument
    // list (§27.6 / §14.5), never by the receiver.
    //
    // §14.1: "an instantiation is the constructed type or constructed member
    // obtained by substituting type arguments for its type parameters" — and
    // §27.6: "A reference's FORMED TYPE is the callee's own signature read as
    // a function type". The callee of a receiver-qualified reference is the
    // member of the receiver's INSTANTIATION, so its signature is read after
    // that substitution — the third arm of the family #10097 (the call's
    // result), #10064 (the call's formals) and this one (the reference's
    // formed type) each closed.
    //
    // fix #10112 (§14.2, v0.361): `bound` is the §14.2 bound the candidate
    // came from, when the caller knows it (`formalTypeAtReceiver`); a bare
    // type-parameter receiver's map is then read AT that bound.
    //
    // fix #10878 (§14.2, v0.366): a field, a property and an indexer are read
    // at the receiver's instantiation by the same rule as a method.
    TypeRef* memberTypeAtReceiverSubst(const TypeRef* pt,
                                        const MemberSymbol* cand,
                                        const ast::Expr* recvTarget,
                                        const TypeRef* bound = nullptr);
    // fix #6667 (§26.5 rule 2, §27.3, v0.359): the free-type-variable
    // binding (T -> the receiver's concrete instantiation) of the extension
    // BLOCK that declares the extension member `m`, for the receiver type
    // `recv`. §26.5 step 2: "the block-level type parameter is inferred from
    // the receiver's type". Empty when `m` is not an extension member, when
    // the block declares no free type variable, or when the receiver does
    // not match the block's head.
    std::vector<std::pair<std::string, TypeRef*>>
    extensionBlockBindingFor(const MethodSymbol* m, const TypeRef* recv) const;
    // fix #6268 (§27.3 / §22.6, v0.339): procedure lambda literals whose
    // §27.3 target check the lambda arm DEFERRED because the threaded formal
    // belonged to one member of an overload set (`pendingLambdaTargetAmbiguous_`).
    // The call / `new` site checks each against the formal of the candidate
    // overload resolution finally CHOSE (`checkDeferredProcedureLambdaArgs`).
    std::unordered_set<const ast::LambdaExpr*> deferredProcedureLambdas_;
    // `formalTypeAt(j)` is the chosen candidate's declared type of formal j;
    // `paramToArg` its §22.5 binding of the call's arguments.
    void checkDeferredProcedureLambdaArgs(
        const std::vector<ast::CallArgument>& args,
        const std::vector<int>& paramToArg,
        const std::function<const TypeRef*(std::size_t)>& formalTypeAt);

    // > 0 while `retypeOverloadLambda` visits a body that was typed before.
    int lambdaRetypeDepth_ = 0;

    // fix #10604 fix-forward (§22.6 *Lambda-literal arguments*, §14.5
    // *Interaction with overloading*, v0.363): a call whose LAMBDA-LITERAL
    // argument the pre-resolution visit typed against ONE member of an
    // overload set. §22.6: "The lambda's parameters take the CANDIDATE's
    // (substituted) parameter types" — so a lambda typed against one
    // candidate's row is evidence about THAT candidate only, and the §22.6
    // resolution must judge every candidate on its own row. The
    // pre-resolution visit registers the call here; the resolution reads the
    // registration to judge the lambda column per candidate and to record
    // the WINNER's substituted formal, and the call site re-types the lambda
    // against that formal once the resolution has picked one.
    struct OverloadLambdaCall {
        // The lambda-literal arguments, by their index in `ce.args`.
        std::vector<std::size_t> lambdaArgs;
        // The diagnostics the pre-resolution visit's typing of each lambda
        // argument produced, in the same order as `lambdaArgs`. They are
        // rolled back where they were produced and re-reported by the
        // WINNER's typing (§22.6 — the losing candidate's row must not
        // blame the program).
        std::vector<std::vector<Diagnostic>> lambdaDiags;
        // The WINNER's substituted formal at each argument index, filled by
        // the resolution; null where the winner's row has no formal there.
        std::vector<const TypeRef*> winnerSlots;
    };
    std::unordered_map<const ast::CallExpr*, OverloadLambdaCall>
        overloadLambdaCalls_;
    // The same for a constructor's lambda argument, which is typed at the first
    // constructor of the call's arity before the resolution: the diagnostics of
    // that typing, until the selected constructor's row replaces them
    // (`gradeConstructorLambdas`) or the construction is left (`visitExpr`).
    std::unordered_map<const ast::LambdaExpr*, std::vector<Diagnostic>>
        constructorLambdaDiags_;
    // Does a lambda argument take a row of its own from each candidate (§22.6
    // *Lambda-literal arguments*)? One with an unannotated parameter does, and so
    // does one that returns a collection literal, which "has no self-determined
    // return type" (§14.5 phase 2).
    bool lambdaTakesCandidateRow(const ast::LambdaExpr& lam) const {
        return std::any_of(lam.params.begin(), lam.params.end(),
                           [](const auto& p) { return !p.type; }) ||
               lambdaReturnsCollectionLiteral(lam);
    }
    // A row such a literal-returning lambda was typed at, and what came of it.
    struct LiteralLambdaRow {
        std::vector<TypeRef*> params;
        const TypeRef* ret = nullptr;
        bool retOwned = false;
        TypeRef* type = nullptr;  // the lambda's own, as typed there
        bool failed = false;  // the body does not type at this row
        bool clean = false;   // no diagnostic at all
    };
    struct LiteralLambdaRows {
        std::vector<LiteralLambdaRow> judged;
        std::size_t typedAt = 0;  // the row the body is typed at now
    };
    // The rows of a literal-returning lambda of the call being resolved. A body
    // is typed once per distinct row: the lambdas of nested calls would otherwise
    // be typed again for every candidate of every call around them.
    std::unordered_map<const ast::LambdaExpr*, LiteralLambdaRows>
        literalLambdaRows_;
    static LiteralLambdaRow rowOf(const TypeRef& slot);
    static bool sameRow(const LiteralLambdaRow& a, const LiteralLambdaRow& b);
    // The literals `lam` returns, nested ones too, keep no type of a row typed
    // before: a literal has the type of its target alone (§15.4).
    void forgetReturnedLiteralTypes(const ast::LambdaExpr& lam);
    // Types `lam` at the row the pending target names and records the outcome.
    // `first`: the argument visit of its call, before the resolution.
    void visitLiteralLambda(const ast::LambdaExpr& lam, bool first);
    // Is a candidate applicable at the literal-returning lambda `lam`, its
    // parameter type `slot`? §22.6 *Lambda-literal arguments*: "when its
    // substituted return slot is closed and admits the literal (§15.4), and the
    // position ranks converting, never exact".
    bool literalLambdaApplies(const ast::LambdaExpr& lam, const TypeRef* slot,
                              bool openReturn = false);
    // What its type alone decides of that: the parameters and the literal's form.
    bool literalLambdaFitsSlot(const ast::LambdaExpr& lam, const TypeRef* slot);
    // The written parameter types of `lam` against a slot of the same parameter
    // count. // per §27.1.1, §27.3
    bool writtenLambdaParamsFit(const ast::LambdaExpr& lam, const TypeRef& slot);
    // The literals it returns at the closed return slot `ret`, graded from the
    // types their elements have whatever the slot; `Unknown` where an element
    // takes a type from it.
    CellGrade gradeReturnedLiterals(const ast::LambdaExpr& lam,
                                    const TypeRef* ret);
    // The selected candidate's row, which speaks for the call.
    void typeLambdaAtSelectedRow(const ast::LambdaExpr& lam, const TypeRef* slot);
    // The same-name members of `ms`'s extension block that bind this call's
    // arguments. `ranked`: the §22.6 ranking reads their rows; a generic block
    // or member is only filtered (`resolveMethodOverload`).
    std::size_t extensionBlockCandidates(const MethodSymbol& ms,
                                         const ast::CallExpr& ce, bool& ranked);
    // What a constructor's lambda arguments keep of the diagnostics of their
    // first typing, when no selected row has replaced them.
    void releaseConstructorLambdaDiags(const ast::NewExpr& ne);
    // fix #10604 fix-forward (§22.6 *Lambda-literal arguments*, v0.363):
    // re-type a lambda-literal argument against a CANDIDATE's substituted
    // formal (§22.6: "The lambda's parameters take the candidate's
    // (substituted) parameter types"). The lambda's parameters take that
    // row, its body is typed against them (§27.3), and its INFERRED RETURN
    // TYPE is returned — the type §22.6 judges the position by. The
    // winner's row is the call's row; a losing candidate's row never speaks
    // for this call. `openReturn` leaves the return slot open, for the
    // §14.5 phase-2 case where the slot names a type parameter the inferred
    // return type is to bind. `writtenTarget` (fix #11179): `slot` is no
    // candidate's row but a type written for this position (a collection
    // literal's element type), so the §27.3 check runs here.
    const TypeRef* retypeOverloadLambda(const ast::LambdaExpr& lam,
                                         const TypeRef* slot,
                                         bool openReturn = false,
                                         bool writtenTarget = false);

    // fix #6312 (§14.5, §22.6, v0.338): a call whose explicit type-argument
    // list left exactly ONE generic candidate of an overload set, mapped to
    // that candidate. `resolveMethodOverload` returns such a sole survivor
    // without judging its substituted signature, so `checkCallArity` runs
    // the single-candidate argument check on it (the same
    // `checkArgsAgainstParams` a non-overloaded generic method gets).
    std::unordered_map<const ast::CallExpr*, MethodSymbol*>
        explicitListSoleSurvivor_;

    // §22.6/§12.1 (#1090): collect every same-name method overload visible on
    // `start` and its base classes, most-derived first, with a more-derived
    // overload shadowing a less-derived one of the same signature (so an
    // override does not duplicate the method it overrides). Lets overload
    // resolution and the arity check see an overload declared in a base class
    // that `lookupMember`'s first-match BFS stopped short of.
    void collectHierarchyOverloads(TypeSymbol* start, std::string_view name,
                                   std::vector<MethodSymbol*>& out);

    // fix #10039 (§14.2 *Interface conformance*, §22.6, v0.361): the §22.6
    // candidate set of a call whose RECEIVER is a bare type parameter is the
    // UNION of the same-name members of EVERY bound the parameter's
    // constraints establish (§14.2: "Inside the generic body, T's surface
    // includes IFoo's members" — for EVERY bound). Two members that are THE
    // SAME overload (§22.6's identity) are ONE member of the surface and are
    // merged; two that agree on the identity but disagree on the declared
    // result are both kept, and §22.6's ambiguity rule reports them.
    // `callee` is the call's callee expression (the `.` spelling's member
    // access or the `?.` spelling's null-conditional member — §7.5 rule 2
    // resolves `x?.M` as `x.M` does). A receiver that is not a bare type
    // parameter adds nothing.
    //
    // fix #10112 (§14.2 *Type-parameter bounds*, v0.361): `outBounds`, when
    // given, receives the §14.2 BOUND each collected member came from, in
    // step with `out` (a null entry for a member that no bound contributed).
    // The bound is what says at WHICH INSTANTIATION a member is read, and a
    // type parameter may be bounded by the SAME generic interface at two
    // arguments (`where E: IA<int>, IA<string>`) — the two instantiations
    // contribute two DISTINCT overloads (§22.6), which the bound identifies.
    void collectConstraintBoundOverloads(
        const ast::Expr* callee, std::string_view memberName,
        std::vector<MethodSymbol*>& out,
        std::vector<const TypeRef*>* outBounds = nullptr);

    // §27.6 (issue #4978, v0.307): target-typed overload selection for a
    // bare method reference. When a method reference is formed against a
    // target function type, the compiler selects the overload whose signature
    // unifies with the target under §5.1; among unifying candidates, the
    // exact-preferred ranking picks the unique exact winner (§22.6's posture
    // applied to a reference's signature). Returns:
    //   - SingleOverload: the only same-name method on the receiver, no
    //     selection needed (the formation site keeps the existing path).
    //   - Unique: the unique chosen overload; `winnerOut` is set to a Function
    //     TypeRef for that overload, suitable for the §5.1 formation-site
    //     check.
    //   - Ambiguous: multiple overloads unify with no unique exact-preferred
    //     winner; the caller reports the candidates.
    //   - NoFit: no overload fits the target; the caller falls through to the
    //     §5.1 mismatch path, which rejects.
    enum class MethodRefOverloadResult {
        SingleOverload,
        Unique,
        Ambiguous,
        NoFit,
    };
    MethodRefOverloadResult selectMethodRefOverload(const ast::Expr* fromExpr,
                                                    const TypeRef* target,
                                                    const TypeRef*& winnerOut);
    // §27.6 (v0.338, #5814): built-in `Math.Abs` method-group selection.
    bool isMathAbsReference(const ast::Expr* e) const;
    TypeRef* selectMathAbsOverload(
        const ast::Expr* fromExpr, TypeRef* to, SourceLocation loc,
        const std::unordered_set<std::string_view>* freeTypeParamNames);

    // §27.6 (issue #4978, v0.307): build a Function TypeRef from a
    // MethodSymbol — mirror of the bare-method-access TypeRef construction
    // in `resolveMemberAccess` / `resolveExtensionMember` (ExprTypecheck_Calls.cpp),
    // hoisted here so the formation-site overload selector can mint one
    // candidate per overload without re-running the source-side resolver.
    // Returns nullptr if the symbol lacks enough information (no param types,
    // no return type).
    //
    // fix #10426 (§27.6 / §14.1, v0.361): `recvTarget` is the
    // receiver-qualified reference's receiver (`v.M` / `v?.M`); the formed
    // type is then read at the RECEIVER's instantiation (the declaring type's
    // type parameters substituted), null for the type-qualified and bare
    // spellings, which have no receiver.
    TypeRef* buildMethodRefType(const MethodSymbol* ms,
                                const ast::Expr* recvTarget = nullptr);

    // fix #9646 (§7.5 / §27.6, v0.377): the `?.` SPELLING of a METHOD
    // REFERENCE — `x?.M` in VALUE position — and the type it carries.
    //
    // The `.` spelling types the reference in `resolveMemberAccess` (the
    // §27.6 / issue #436 block), and the `?.` spelling is a DISTINCT AST
    // node (`ast::NullCondMemberExpr`), so it was left UNTYPED and every
    // reader that asks the node for its type read NOTHING. §7.5 rule 2
    // (v0.359): "`x?.M` resolves `M` as `x.M` does" — so the type is the
    // `.` spelling's type with the ONE difference §7.5 states: "The result
    // type is always nullable."
    //
    // The formed type is `buildMethodRefType`'s — the callee's own signature
    // read as a function type at the RECEIVER's instantiation (§27.6 /
    // §14.1) — the SAME helper the `.` spelling and the #9614
    // formation-site synthesis use, so the two spellings of ONE member
    // cannot disagree about the reference's shape.
    //
    // Null when the member is not one this spelling forms — each gate keeps
    // the refusal the `.` spelling's own path reports (see the definition).
    TypeRef* nullCondMethodRefType(const ast::NullCondMemberExpr& nm,
                                    Symbol* member);

    // §27.6 (v0.355): the candidate set a method reference's overload
    // selection ranks over. For an ordinary method it is the same-name
    // overloads of the receiver's class hierarchy (`collectHierarchyOverloads`);
    // for an EXTENSION member it is the same-name members of the extension
    // BLOCK that declares it — an extension method has no `parent` TypeSymbol
    // (§26.1), so the hierarchy walk finds nothing and the selection silently
    // degraded to "the first-declared member", which is the #8121 gap.
    //
    // fix #8205 (§27.6 / §26.5, v0.355): for a RECEIVER-QUALIFIED reference
    // (`refExpr` = the `v.Name` member access) the extension set is the union
    // of the applicable members of EVERY block the call `v.Name(…)` would
    // consult, not the one block the bare lookup stopped at.
    //
    // `ambiguousArities`, when given, receives each parameter count at which
    // that union's per-arity lookup is a §26.5 rule-4 tie: the member the set
    // carries at such an arity is the tie's fallback, and selecting it is the
    // same ambiguity the call `v.Name(…)` of that arity reports.
    std::vector<MethodSymbol*> methodRefOverloadCandidates(
        const MethodSymbol* ms, const ast::Expr* refExpr = nullptr,
        std::vector<std::size_t>* ambiguousArities = nullptr);
    // fix #8205 (§27.6, v0.355): the no-target / rule-4 method-reference
    // diagnostics already reported, so a reference reached by two checks (a
    // call's special-cased argument check and the ordinary §5.1 one) is
    // diagnosed once. Keyed by the reference node; the record names the
    // diagnostic itself (its index in `ctx_.diagnostics().diagnostics()`, its
    // location and its text), and is honoured only while THAT diagnostic is
    // still in the engine. A speculative visit (the #8203 LINQ-operator
    // argument peek, the #6529 / #7778 `?.` twins) discards its diagnostics
    // with `rollbackTo`, and the re-visit that follows must report again —
    // so no rollback site has to remember this record. Before: a persistent
    // set remembered the peek's report, and the real visit reported nothing:
    // `o.Where((lambda() => do var f := V.Len; return 1; end)())` over an
    // overloaded `Len` compiled (MEASURED, rev-8205b r23/r25). Consult it
    // only through `methodRefAmbiguityAlreadyReported` /
    // `recordMethodRefAmbiguity`.
    struct MethodRefAmbiguityRecord {
        std::size_t index = 0;
        SourceLocation location;
        std::string message;
    };
    std::unordered_map<const ast::Expr*, MethodRefAmbiguityRecord>
        methodRefAmbiguityReported_;
    // True iff `ref`'s recorded diagnostic is still in the engine (not rolled
    // back): the recorded index is in range and the error there is the one
    // recorded (same location, same text).
    bool methodRefAmbiguityAlreadyReported(const ast::Expr* ref) const;
    // Records that the diagnostic at index `idx` — already reported — is
    // `ref`'s. No-op when nothing was reported at `idx`.
    void recordMethodRefAmbiguity(const ast::Expr* ref, std::size_t idx);

    // §27.6 (v0.355): the function type a method reference over an EXTENSION
    // member forms. The type-qualified (unbound) spelling carries the
    // receiver as its FIRST parameter; the receiver-qualified (bound) spelling
    // has the method's own parameters only. The block's free type variables
    // are substituted by the binding the formation recorded (§26.4), so a
    // reference over `extension Array<T>`'s member `Head(): T` forms
    // `() -> int` at an `Array<int>` receiver.
    //
    // `substitute` is false for the CALL spelling: the call's own typing
    // (`typeCall`) substitutes the extension's free vars itself, and the
    // callee's expression type is not the call's type.
    TypeRef* buildExtensionRefType(const MethodSymbol* ms,
                                   const ast::Expr* refExpr,
                                   bool substitute);

    // §27.6 (v0.355): is this member access the UNBOUND (type-qualified)
    // spelling of an extension-member reference — `V.Len`, `int.Doubled` —
    // whose function type carries the receiver as its FIRST parameter? The
    // receiver-qualified spelling (`v.Len`) is BOUND: the receiver is
    // captured and the function has the method's own parameters only.
    bool extensionRefIsUnbound(const ast::MemberAccessExpr& ma);

    // fix #9811 (§27.6 / §26.5 rule 2, v0.360): form the type-qualified
    // reference `T.P` over the INSTANCE property `P` of `recvTy` as the getter
    // `(T) -> P` (ExprTypecheck.cpp). Returns false only for a null `recvTy`.
    bool formTypeQualifiedPropertyRef(const ast::MemberAccessExpr& ma,
                                      TypeRef* recvTy);

    // Types a lambda the compiler made, at the parameter types it was made
    // for. What the enclosing site seeded for a lambda ARGUMENT is set aside.
    void typeSynthesizedLambda(const ast::LambdaExpr& lam,
                               std::vector<TypeRef*> paramTypes);

    // §27.6 (#10910): gives `ref`, a reference to the method `member` of the
    // built-in type of `target`, its symbol and formed type.
    void formBuiltinMethodRef(const ast::Expr& ref, const ast::Expr* target,
                              std::string_view member);

    // §27.6 (issue #4978, v0.307): the spec's no-target rule — "When no
    // target type is available (e.g., `var f := Math.Abs;` with no
    // annotation), the reference is ambiguous and the compiler reports an
    // error pointing to the candidate overloads." Detects a bare method
    // reference used at a use site that does NOT carry a target function
    // type (the formation-site selector in `checkAssignable` only fires
    // when the LHS / parameter slot supplies a target; this covers every
    // other consumer — `var f := M.On;`, a field initializer, an assignment
    // whose RHS has no LHS ascription, …). Returns true and emits the
    // ambiguity diagnostic when the rule fires; returns false otherwise.
    bool reportUncalledOverloadedMethodRef(const ast::Expr* initExpr,
                                           SourceLocation loc);

    // §14.5 (v0.184, #1686): a `ref`/`out` argument bound to a generic
    // method's type parameter must unify EXACTLY with the parameter's
    // substituted type — no conversion, and no join across conflicting
    // occurrences, at either the binding or the later applicability check.
    // Runs UNCONDITIONALLY (independent of whether the call's return type
    // needs a substitution) for a call to a generic method that has at
    // least one ref/out parameter whose declared type mentions a method
    // type parameter. Returns true when a §14.5 diagnostic was emitted, in
    // which case the caller must stop typing the call (no codegen for a
    // rejected call).
    bool checkGenericRefOutExactUnification(const ast::CallExpr& ce,
                                            const ast::MethodDecl* md);

    // Slices T5/T6/T7: shared check of an all-positional argument list
    // against a parameter list — argument count within [required,
    // total] (optional params lower the minimum), then per-argument
    // assignability. Callers must have already ruled out named args
    // and overload ambiguity.
    //
    // fix #4233 (§26.4/§26.5, v0.298): `extBinding` is the extension's own
    // free-type-variable → concrete-TypeRef binding (the same one
    // `lookupExtensionMember` computes and `ctx_.setExprExtBinding` records
    // on the call's MemberAccessExpr, keyed by `ctx_.exprExtBinding`) — non-
    // null only for a call to an extension method whose signature mentions
    // the extension's free var. When present, each parameter's declared type
    // is substituted through it (mirroring the return-type substitution
    // `ExprTC::typeCall` already runs for the same call) before the
    // assignability check, so `Test(x: W)` on a `Box<int>` receiver checks
    // the argument against `int`, not the unresolved `W` — closing both the
    // #4233 arity-diagnostic-for-a-correct-call defect AND a wrongly-typed
    // argument silently reaching codegen as a type-mismatched IR crash.
    //
    // fix #4325 (§5.1 / §11.2, v0.298): `explicitSubst` is the METHOD's own
    // type-parameter → concrete-TypeRef binding for the EXPLICITLY
    // specified type arguments (`M<T: IBar>.Foo(arg)` — `T → IBar`) — non-
    // null only for a call that wrote `<TypeArg, …>` at the call site. The
    // `typeCall` slice already substitutes it into the call's RETURN type
    // (`rt = substituteReturnType(rt, explicitSubst)`, ~L3490), but the
    // per-argument §5.1 assignability check below ran against the raw,
    // unsubstituted parameter type — so for `MakeArr<T>(x: T)` called as
    // `MakeArr<IHolder>(new Widget3(s))` the parameter was typed as the
    // bare `T`, `checkAssignable`'s free-type-var fallback silently
    // accepted the non-conforming `Widget3` against `IHolder`'s constraint
    // (§11.2 nominal-conformance via `isSubtype`), and codegen dispatched
    // the interface call through a null itable slot — a SIGSEGV
    // (measured, identical to #4302's crash signature). Substituting the
    // explicit type args into `paramTy` BEFORE the §5.1 check lets the
    // same `checkAssignable` authority that already rejects the
    // non-generic twin (`plain_call_argument_noconform_rejected_control`,
    // #4310's suite) reject this one too — `IHolder` is a Named with a
    // declaration, so `Widget3` is not a subtype and the diagnostic
    // fires.
    // fix #9956 (§14.5 phase 1 + §22.6, v0.361): `inferredSubst` is the
    // type-argument binding INFERRED for this call (§14.5 phase 1). The
    // §5.1 check above runs against the SUBSTITUTED parameter type: §14.5
    // phase 1 puts the conversions "afterward, argument by argument, at the
    // §22.6 applicability check against the substituted signature", and §22.6
    // step 3 runs "applicability over the (substituted) signatures". The
    // EXPLICIT binding above is one half of that; this is the INFERRED half.
    // A type parameter that appears only INSIDE a function-typed parameter
    // slot (`Reverse<T>(cmp: (T, T) -> int)`) has no deferral in the
    // function-value slot comparison (§27.1.1), so an unsubstituted
    // `(T, T) -> int` target rejected the argument that the substituted
    // signature admits.
    void checkArgsAgainstParams(
        const std::vector<ast::Param>& params,
        const std::vector<ast::CallArgument>& args, SourceLocation loc,
        const std::string& calleeDesc,
        const ast::Expr* classTarget = nullptr,
        TypeSymbol* classParent = nullptr,
        const ast::MethodDecl* calleeMethodDecl = nullptr,
        const std::vector<std::pair<std::string, TypeRef*>>* extBinding =
            nullptr,
        const std::unordered_map<std::string_view, TypeRef*>* explicitSubst =
            nullptr,
        const std::unordered_map<std::string_view, TypeRef*>* inferredSubst =
            nullptr,
        // fix #10112 (§14.2 *Type-parameter bounds*, v0.361): the §14.2 bound
        // the callee came from — the instantiation its member is read at, so
        // the per-argument §5.1 check compares the argument with the formal
        // AS SUBSTITUTATED AT THAT BOUND. Null when the callee did not come
        // from a bound.
        const TypeRef* constraintBound = nullptr,
        // fix #11357 (§14.1 / §5.1 / §12.8, v0.376): the BASE class's
        // instantiation AT THIS SITE — `class E<V>: VB<V>` instantiates `VB`
        // at `V`. A `base(...)` chain call into a GENERIC base passes it, and
        // the base's own formal types (written in terms of the BASE's type
        // parameters) are read through it before the §5.1 comparison; the
        // substitution is `sema::typeAtInstantiation`, the §14.1 authority
        // for reading a declared type at an instantiation. Null for every
        // other callee, and `classParent` is then the BASE class (the
        // receiver of the chain call), so the authority has the declaration
        // whose parameters it substitutes.
        const TypeRef* baseInstantiation = nullptr);

    // fix #9984 / #10876 / #10877 (§27.1 / §22.3 / §5.1, v0.377): the rules
    // for a call through a function-typed VALUE — the arity (§27.1: calls
    // are positional and a function type declares no default), the call-site
    // MARKER rule (§22.3: a `ref` parameter is filled by a `ref` argument),
    // §22.3's *Exact referent type* for a `ref`/`out` argument, and §5.1's
    // assignability for every other argument.
    void checkFunctionValueCallArgs(const ast::CallExpr& ce, const TypeRef* ft);

    // fix #9984 / #10876 / #10877 (§22.3 *Exact referent type*, v0.377): the
    // SHARED comparison and diagnostic for a `ref`/`out` argument at a call
    // site — "The argument's static type must be exactly the parameter's
    // referent type". Returns true when the types do not match (the
    // diagnostic is then emitted). Read by the METHOD path
    // (`checkArgsAgainstParams`) and by the function-VALUE path
    // (`checkFunctionValueCallArgs`), so the two paths say the same thing.
    //
    // `paramDesc` is the parameter's own description — its name in backticks
    // (the method path's spelling) or its POSITION, where a function type
    // spells no name (§27.1: "Names are documentation only").
    bool refOutReferentTypeMismatch(const ast::Expr& argValue,
                                    const TypeRef* argTy,
                                    const TypeRef* referentTy,
                                    std::string_view argModifier,
                                    const std::string& paramDesc,
                                    const std::string& calleeDesc);

    // fix-forward #5469 (§14.2 / §5.1, v0.315): the CONSTRAINT's own
    // substitution map for a receiver that is ITSELF an unsubstituted type
    // parameter. `substituteMemberType` resolves a receiver CLASS's params
    // from the receiver's concrete generic arguments; it cannot resolve them
    // when the receiver is a bare `Kind::Named` type parameter with no
    // declaration and no generic args (`a: T` in
    // `F<T>(a: T) where T: IEquatable<Other>`), because there is nothing to
    // map FROM. The binding for `IEquatable`'s own `T` is the CONSTRAINT's
    // type argument (`Other`), reachable only through the receiver's
    // `where`-clause. Returns the interface-param-name -> constraint-arg map
    // for the constraint whose bound DECLARATION is `memberParent`, or an
    // empty map when the receiver is not a constrained bare type parameter
    // (in which case every caller keeps its existing behaviour).
    //
    // fix #10112 (§14.2 *Type-parameter bounds*, v0.361): `bound`, when
    // given, is the §14.2 bound the member came from, and the map is read AT
    // THAT BOUND. A type parameter bounded by the SAME generic interface at
    // two arguments (`where E: IA<int>, IA<string>`) has two bounds with the
    // same DECLARATION and different instantiations; the declaration alone
    // cannot say which one a member is read at, so the caller that knows
    // (the member's own bound) says it here. With `bound` null the first
    // matching bound is used, as before.
    std::unordered_map<std::string_view, TypeRef*>
    constraintReceiverSubst(const ast::Expr* receiver, TypeSymbol* memberParent,
                            const TypeRef* bound = nullptr);

    // Slice T7: check `new T(args)` against T's sole constructor (if
    // any). Zero declared constructors → the implicit default ctor
    // takes no arguments. Multiple constructors → overload resolution
    // is deferred, so skip.
    void checkNewExprArgs(const ast::NewExpr& ne, TypeSymbol* t);

    // fix #11021 (§22.4 / §22.6, v0.368): an inline `out` argument takes its
    // type from the parameter, so it has none to rank the candidates by.
    // Removes its column from `resolveOverload`'s argument-ordered inputs.
    static void dropInlineOutColumns(
        const std::vector<ast::CallArgument>& args,
        std::vector<std::vector<const TypeRef*>>& paramTypes,
        std::vector<const TypeRef*>& argTypes,
        std::vector<const ast::Expr*>& argExprs, std::vector<bool>& refOutCol);

    // fix #11021 (§22.4 / §22.6 / §14.1, v0.368): `ne` calls the constructor
    // `ctor` of `t`, and `paramToArg` is the §22.5 binding. Gives every
    // inline `out` recipient the type of the `out` parameter that it binds, at
    // the constructed type. Before the constructor was known the recipient
    // could only take the type of the first one with the same number of
    // parameters, as declared.
    void typeInlineOutArguments(const ast::NewExpr& ne, TypeSymbol* t,
                                const ConstructorSymbol& ctor,
                                const std::vector<int>& paramToArg);

    // fix #5099 (§22.6 stage 7 / §22.7 / §22.10, v0.307): at `new C(...)` on a
    // LOCAL class that has both a primary constructor and body constructors,
    // rank the primary together with the body constructors and report a
    // §22.6 stage-8 ambiguity when no candidate is unambiguously better.
    // Returns true when an error was reported. Any other outcome leaves the
    // call on its existing deferred path.
    //
    // fix #8134 (§22.6 / §22.15, v0.355): the ranking's §22.6 WINNER is also
    // PUBLISHED for the pure-body throw carve-out (`SemaContext::setPureNewCtor`
    // / `setPureNewCtorIsPrimary`) — the carve-out asks which constructor a
    // `new E(...)` invokes, and the LOCAL combined form defers to codegen, so
    // nothing else on the table carries the answer. Publishing the compiler's
    // own ranking is what stops a SECOND ranking from being built in the
    // checker (the review r40-rev-8134's FINDING 1).
    bool resolvePrimaryBodyCtorOverload(const ast::NewExpr& ne, TypeSymbol* t);

    // fix #4170 (§35.1/§35.2/§35.3, v0.295; mirrors #4163's §5.4/§10
    // enum rejection): neither an enum nor a choice has a constructor
    // for `new` to resolve to — an enum value comes from the int→enum
    // cast `E(n)` (§5.4/§10, #960), a choice's construction *is* case
    // selection, `Type.Case(args)` (§35.1/§35.2/§35.3, #4163). This is
    // the SINGLE authority both `rt`-resolution sites feed: the
    // explicit `new T(...)` NewExpr-typing arm (ExprTypecheck_Exprs.cpp)
    // and the two §17.7 typeless `new()` shorthand call sites in this
    // file (field-initializer and local-decl) — before #4170 the
    // shorthand sites had no Enum/Choice arm at all, so `new()`
    // target-typed to either kind was silently typed and reached
    // codegen exactly as the (#4163-fixed) explicit spelling once did:
    // a SIGSEGV for choice (no case discriminant reaches the
    // `case`-statement lowering) and an IR-verifier backstop for enum.
    // Reports the appropriate diagnostic and returns true iff `rt`
    // names an Enum or Choice (i.e. iff it rejected); callers should
    // treat a `true` return the same way the explicit arm's original
    // two `if` blocks did — diagnose and continue, since later checks
    // in the same NewExpr-typing block (e.g. §14.5 generic-arity) still
    // apply to the same node.
    bool rejectNewOnEnumOrChoice(const ast::NewExpr& ne, const TypeRef* rt);

    // fix s17_7_0003 (§17.7 / §15.1, v0.307; sibling of `rejectNewOnEnumOrChoice`
    // just above, same shape): inline arrays declare no constructors — §17.7,
    // verbatim: "`new [3]int(0, 1, 2)` is rejected by the type checker —
    // inline arrays do not declare constructors, and the `new` syntax has no
    // meaning on them." `rt->kind` for an inline-array type spelling (`[N]T`,
    // §15.1) is `TypeRef::Kind::InlineArray`, a kind every existing `new`-
    // classification predicate in this file guards past with
    // `rt->kind == TypeRef::Kind::Named` — so `new [3]int(0, 1, 2)` fell
    // through every one of them, typed cleanly with its args silently
    // discarded, instead of being rejected. Single authority for both the
    // explicit `new T(...)` arm (ExprTypecheck_Exprs.cpp) and the four
    // §17.7 shorthand call sites in ExprTypecheck.cpp, mirroring
    // `rejectNewOnEnumOrChoice`. Returns true iff `rt` is an inline-array
    // type (i.e. iff it rejected).
    bool rejectNewOnInlineArray(const ast::NewExpr& ne, const TypeRef* rt);

    // fix #4176 (§3.1/§3.2, §11.7, §12.5, §17.7, v0.298): sibling of
    // `rejectNewOnEnumOrChoice` just above, same shape — the single
    // authority for "does `new` construct a value of this NAMED
    // CLASS-SHAPED kind": an abstract class, a `closed` class, a `static`
    // class, and an interface all have no instance to mint. This logic
    // ("Slice S11") already existed inline in the explicit `new T(...)`
    // NewExpr-typing arm (ExprTypecheck_Exprs.cpp); #4176 found the two
    // §17.7 typeless `new()` shorthand call sites in this file
    // (field-initializer and local-decl) never reached it at all — their
    // own `rt`-resolution routed straight to `checkNewExprArgs` for
    // `TypeDeclKind::Class` and nothing else — so `w: ISomeInterface :=
    // new();` with no implementing class in scope reached codegen with no
    // vtable to install and SEGFAULTed on first virtual dispatch (exit
    // 139); `w: AbstractThing := new();` crashes identically through the
    // same shorthand gap. Reports the appropriate diagnostic and returns
    // true iff `rt` names one of the four non-instantiable kinds;
    // callers should treat a `true` return the same way the explicit
    // arm's original if/else-if chain did — diagnose and skip the
    // Class/Record constructor-arg check below, since there is no
    // constructor to check args against.
    bool rejectNewOnNonInstantiableKind(const ast::NewExpr& ne,
                                         const TypeRef* rt);

    // fix #4249 (§17.7, v0.306; third sibling of `rejectNewOnEnumOrChoice`
    // and `rejectNewOnNonInstantiableKind` above, same shape): the single
    // authority for "§17.7 does not admit the `new()` shorthand HERE".
    // §17.7's written-declared-type family gives its member (v) three
    // declared-result positions, and the shorthand's own subset takes only
    // the first: "The shorthand is permitted at the written-declared-type
    // positions (i), (ii), (iii) and the `return e;` statement of (v) ...
    // It is **not** permitted at an expression body or at a lambda's
    // ascribed return". #4208 wired position (iii) and the `return e;`
    // statement of (v), and gated that wiring on `!inLambda_` so the
    // carve-out held — but declining to TYPE the shorthand is not the same
    // as DIAGNOSING it. The untyped NewExpr simply fell through to codegen's
    // #2491 zero/null backstop, so both spellings of a lambda's ascribed
    // return — `lambda(): W => do return new(); end` (an `internal:` Warning,
    // measured) and `lambda(): W => new()` (no diagnostic at all, measured) —
    // compiled and then SEGV'd (exit 139, 60/60 runs) on the first member
    // read of the null they returned. That is the same silent-wrong-answer
    // class #4170/#4176 closed at the other shorthand sites, and #4208
    // removed from the method-return position, left standing at this one.
    // Reports the §17.7 exclusion at the operand's own span.
    // `lam->retType != nullptr` means the lambda HAS an explicit `: T`
    // ascription (ascribed-return clause governs); otherwise the return type
    // arrived only by target inference, and the general-expression-context
    // clause governs (§17.7, v0.306, fix #4498).
    // `rt` names the type in the suggested explicit spelling.
    void rejectNewShorthandAtLambdaReturn(const ast::NewExpr& ne,
                                           const ast::LambdaExpr* lam,
                                           const TypeRef* rt);

    // fix s17_7_0008 (§17.7, v0.307; fourth sibling of
    // `rejectNewShorthandAtLambdaReturn` just above, same shape — the OTHER
    // half of the SAME exclusion clause it closes): "It is **not** permitted
    // at an expression body (`=> new()`) or at a lambda's ascribed return."
    // #4249 closed the lambda's-ascribed-return half (both its block-form
    // `do return new(); end` and bare-arrow spellings); this closes the
    // expression-body half — a member (method/operator/property-getter/
    // accessor) whose body is `=> new()` with no target-type wiring at this
    // position (§17.7's written-declared-type family (v) grants the
    // shorthand only the `return e;` STATEMENT, not the expression-body
    // spelling of the same declared-result member). Runs in
    // `runMethodBody`'s `exprBody` branch (ExprTypecheck.cpp), BEFORE the
    // body visit — for a typeless NewExpr the visit types nothing and
    // reports nothing on its own, so without this call the shorthand fell
    // straight through to codegen's #2491 zero/null backstop exactly as the
    // two #4249 spellings did pre-fix. `rt` is the member's declared return
    // type (may be null; handled like the lambda sibling).
    void rejectNewShorthandAtExpressionBody(const ast::NewExpr& ne,
                                             const TypeRef* rt);

    // narrow #4059 further (§9.1 / §9.2 / §9.5, v0.295): true iff
    // `new T()` is permitted on this body record (i.e. NOT the
    // silent-zero-fill defect shape). Returns true when the record
    // (a) has at least one body field/auto-property WITH an `:=`
    // initializer — the field-init text IS the construction (§9.1), or
    // (b) has NO body fields or auto-properties at all (methods-only
    // body or literally-empty body — nothing to silently zero-fill).
    // Returns false only when the body record has at least one body
    // field/auto-property AND NONE of them carry an initializer — the
    // exact shape of the #4059 silent-zero-fill defect. Local records
    // read the AST decl (`FieldDecl::initializer` /
    // `PropertyDecl::autoInitializer`); imported records ask the wire
    // side table (`importedInstanceFieldInitText`,
    // `importedConstValue`). Defined in ExprTypecheck_Calls.cpp.
    bool recordAllowsZeroArgNew(const TypeSymbol& t);

    // fix #3141 (family F3 of umbrella #3152) — §9.1 / §22.5 / §5.1 / §2.8.3
    // rule 4: the positional-record arm of checkNewExprArgs for a record whose
    // positional `ast::Param`s do not exist in this compilation (an IMPORTED
    // record: `ModuleLoader` assigns no `Symbol::decl`, and #2516's synthetic
    // `Param` carries a null `type`). Applies the SAME two rules the local arm
    // gets from checkArgsAgainstParams — §22.5 argument-to-field binding, then
    // §5.1 per-argument assignability — over `recordPositionalFieldSymbols`
    // (the indexed field list, both sides) and `storageComponentType` (the
    // declared type, both sides). Named arguments bind by field name exactly as
    // §22.5 binds them by parameter name.
    //
    // ⚠ There is no modifier-based deferral. §22.10 admits only plain and
    // `owned` in a primary-constructor parameter list, so a modifier changes
    // neither which field an argument binds to nor that field's type; a
    // `ref`/`out` argument takes §14.5's exact-match rule instead of §5.1's,
    // exactly as on the local path. checkImportedNewExprArgs' modifier deferral
    // is right for IT — an imported CONSTRUCTOR may really declare `ref`/`out`
    // parameters — and importing it here left `new Named(ref n, 2)` compiling
    // to a SIGSEGV.
    void checkPositionalNewArgsFromSymbols(const ast::NewExpr& ne,
                                           TypeSymbol* t);

    // fix #3623 (§5.1 / §22.5 / §22.10 / §22.8 step 0, v0.286): the §5.1
    // per-slot assignability check, factored out of `checkPositionalNewArgsFromSymbols`
    // so it runs identically for a `this(...)` chain to a primary constructor
    // — the §22.8 step-0 TWIN of `new T(...)`, see #3583 — and for the imported
    // record path. The chain site had no §5.1 check at all (#3583 deliberately
    // deferred it and filed this issue), so a `this("bad", 1)` against
    // `class B(n: int, s: string)` reached codegen and ran to SIGSEGV.
    // `target` is the resolved `TypeRef` of the call target — a `NewExpr`'s
    // `ne.type` for the `new T(...)` case, `nullptr` for the chain case — and
    // is used only for the generic-param substitution arm; bare non-generic-
    // param slots still run `checkAssignable` without it. `t` is the type
    // symbol the positional fields belong to (the new-target class, or the
    // enclosing class for a chain); `t->genericParams` drives the substitution
    // walk exactly as the inlined loop did. See the body in ExprTypecheck_Calls.cpp.
    // fix #4806 (§12.7 / §22.3, v0.307): suffix for the §22.3 exact-referent
    // diagnostic when the mismatching `ref`/`out` operand is a bare
    // identifier whose §12.7 narrowing was suppressed (it names the DECLARED
    // location). Empty otherwise. Names the copy-out remedy.
    std::string refOutNarrowedCopyOutHint(const ast::Expr& operand,
                                          const TypeRef* paramTy,
                                          std::string_view mod) const;

    void checkPositionalArgsAssignable(
        const std::vector<const Symbol*>& fields, const BindResult& b,
        const std::vector<ast::CallArgument>& args,
        const std::string& desc, const TypeRef* target, const TypeSymbol* t);

    // fix #10489 (§14.1 / §9.1 / §5.1, v0.361): substitute a positional
    // field's DECLARED type at THIS instantiation, when the field's type
    // CARRIES one of the type's own parameters as another type's type
    // ARGUMENT — `record Rw<T>(b: Bx<T>)` at `Rw<int>` has the field's type
    // `Bx<int>`, not `Bx<T>` (§14.1: "an instantiation of a generic
    // declaration is the constructed type or constructed member obtained by
    // substituting type arguments for its type parameters").
    //
    // The engine is `substituteReturnType` — the one the imported generic
    // CLASS's constructor parameters already go through (via
    // `substituteMemberType`), whose constructed-generic arm substitutes each
    // type argument in place and whose #428-phase-B arm resolves an IMPORTED
    // parameter reference (a declaration-less Named with no AST, carrying the
    // parameter's name on `importedName`). The two paths therefore cannot
    // drift.
    //
    // Returns `declared` unchanged when no substitution applies — a
    // non-generic type, a missing target, a target that is not this type's
    // instantiation, or an arity mismatch.
    TypeRef* substitutePositionalFieldType(TypeRef* declared,
                                            const TypeSymbol* t,
                                            const TypeRef* target);

    // §7 / stdlib §9.6 (#2315): a primitive `string` receiver's builtin
    // instance methods (IndexOf/Contains/StartsWith/EndsWith/LastIndexOf/
    // Replace/Split/Insert/Substring/...) declare NON-nullable `string`/
    // `char`/`int` parameters, but the call has no MethodSymbol — `string`
    // is a primitive with no user TypeSymbol — so the ordinary
    // checkCallArity → checkArgsAgainstParams path never runs. An
    // un-narrowed `string?` argument was silently accepted and reached
    // codegen, where the runtime helper's accidental null guard
    // (`bz_str_indexof` opens with `if (!self_p || !sub_p) return -1;`)
    // converted the type error into a "not found"/wrong answer. That guard
    // is load-bearing only while every lowering avoids dereferencing the
    // operand (a new lowering already segfaulted on it once). Run the SAME
    // §7/§12 assignability check the user-method path runs
    // (checkArgsAgainstParams → checkAssignable) against the stdlib-§9.6-
    // declared parameter types, so a builtin string call rejects an
    // un-narrowed `string?` exactly as a user `method Take(x: string)`
    // does. `Equals(other: string?)` is the documented exception (§11.2
    // parameter-nullability widening) and stays admissible; the static
    // `IsNullOrWhiteSpace` takes `string?` and is not reached here (this
    // covers the INSTANCE-receiver path only) — its former sibling
    // `IsNullOrEmpty` was retired entirely (fix #3854, stdlib §9.6, v0.290).
    void checkBuiltinStringCallArgs(const ast::CallExpr& ce);
    // fix #7421 (stdlib §9.6, §5.1, §7.3, §22.6, v0.345): THE DECLARED
    // PARAMETER TYPES of a §9.6 `String` member — the §9.6 gate's OWN
    // question, asked of EVERY member and EVERY parameter position of the
    // head.
    //
    // §9.6 declares each member's parameters, and §5.1's implicit
    // conversions decide whether an argument reaches one of them. The §9.6
    // gate above answers that question for the positions whose DECLARED TYPE
    // it knows; the positions it does not know — `Trim(chars:
    // IEnumerable<char>)`, `Equals(other: string)`, the static
    // `IsNullOrWhiteSpace(value: string?)`, `CompareTo`'s `ignoreCase` — were
    // NOT checked at all, and an argument of a type the declared overload set
    // does not name reached codegen: two of them ABORTED the compiler and one
    // (`Trim(null)`) was SILENTLY ACCEPTED, which §7.3 forbids.
    //
    // THE AUTHORITY is the ONE built-in parameter table
    // (`common::kBuiltinParams`), whose §9.6 rows carry the declared TYPE
    // (§5.1) and the declared NULLABILITY (§7.3) of every position — the
    // same rows the §7.3 nullability gate and the §5.1 admission gate read.
    void checkBuiltinStringDeclaredParams(const ast::CallExpr& ce);
    // fix #7207 (stdlib §3.1, v0.343): the DECLARED SURFACE of the built-in
    // `StringBuilder` — the ARITY and the ARGUMENT TYPES of a member call.
    //
    // `StringBuilder` has no user declaration, so its member surface is
    // EXACTLY what stdlib §3.1 documents for it (the #2457 diagnostic says
    // so, where it rejects a member that is not on that surface). But nothing
    // checked a call against that surface: the built-in members have no
    // MethodSymbol, so §22.5's argument-count check (`checkCallArity`) never
    // ran for them and `resolveMemberAccess` typed the member by NAME alone.
    // A call at an arity §3.1 declares no form for was therefore a SILENT
    // NO-OP (the call did nothing and the program printed a plausible wrong
    // value), and an argument of a type the declared parameter does not take
    // reached codegen as MALFORMED IR.
    //
    // The check is a TABLE of §3.1's declared forms (the same shape as
    // #7140's `string` arity table): a call that matches no declared form is
    // a compile error (§22.5/§22.6 — "a call that matches no declared form
    // is a compile error"), and an argument that does not convert to its
    // declared parameter is a compile error (§5.1).
    //
    // A user-declared class named `StringBuilder` is NOT this surface: it
    // has a declaration, and its own members are checked by the ordinary
    // user-method machinery.
    void checkBuiltinStringBuilderCall(const ast::CallExpr& ce);
    // fix #7218 (stdlib §2.2, stdlib §2.3, §5.1, §22.6, v0.343): the
    // ARGUMENT TYPES of a `Math` / `Convert` static member call.
    //
    // `Math` and `Convert` are compiler built-ins with no user declaration,
    // so their members have no MethodSymbol: §22.5's per-argument
    // assignability check (`checkCallArity` → `checkArgsAgainstParams`) never
    // ran for them, and `resolveMemberAccess` typed the member by NAME alone.
    // An argument of a type the declared parameter does not take therefore
    // reached codegen unchecked — and reached it as MALFORMED IR (the
    // compiler ABORTED inside the LLVM verifier, with no diagnostic and no
    // source location) or, for a `bool` argument, as a SILENT WRONG ANSWER.
    //
    // §5.1 (v0.343) applies the implicit conversions at every position
    // whose target type is DECLARED, and a built-in member's parameter type
    // IS declared (stdlib §2.2 declares `Math.Pow(x: double, y: double):
    // double`; stdlib §2.3 declares the `Convert` family). §22.6's stage 3
    // (v0.343) is that applicability test — "Applicability over the
    // (substituted) signatures: parameter types under the implicit
    // conversions (§5.1)" — and §5.1's constant-narrowing paragraph
    // (v0.343) puts a call argument among the positions the conversions
    // apply at: "Constant narrowing applies at every position where this
    // section's implicit conversions apply — there is no position carve-out:
    // … call arguments (`Set(3)`) …". So the argument must be checked
    // against the declared parameter type and a call that matches NO
    // declared form is an error (§22.6).
    //
    // The check is the shape #7207 established for `StringBuilder`: a TABLE
    // of the declared forms, a §5.1 test per argument, and a diagnostic
    // naming the offending argument and the expected type.
    //
    // A user-declared class named `Math` or `Convert` is NOT this surface:
    // it has a declaration, and its own members are checked by the ordinary
    // user-method machinery.
    void checkBuiltinMathConvertCallArgs(const ast::CallExpr& ce);
    // fix #6782 (§7, §7.3, v0.340): the member and static twin of the check
    // above, for the built-in receivers and type names it does not claim. A
    // resolved `calleeSym` (user or imported method) is left to checkCallArity.
    //
    // fix #6810 (§7, §7.3, §22.5, v0.350): the gate reads the POSITION the
    // NAME binds to (§22.5), never the argument's index, so a named argument
    // is checked at the parameter it names. `builtinNullabilityRefused_`
    // records the calls this gate has already refused that way, so the
    // `Math` / `Convert` gate — which reads the same registry rows — does
    // not report the same nullability a second time (one diagnostic per
    // call).
    void checkBuiltinNullableArgs(const ast::CallExpr& ce, Symbol* calleeSym);
    // fix #6810 (§7 / §22.5, v0.350): the calls whose nullability the §7
    // gate above has already refused at the BOUND position (§22.5's
    // binding).
    std::vector<const ast::CallExpr*> builtinNullabilityRefused_;
    // fix #6810 (§7 / §22.5, v0.350): has the §7 gate already refused this
    // call's nullability?
    bool builtinNullabilityAlreadyRefused(const ast::CallExpr& ce) const {
        for (const ast::CallExpr* c : builtinNullabilityRefused_)
            if (c == &ce) return true;
        return false;
    }
    // fix #6882 (§22.5, §22.6, stdlib §2.1, v0.377): the calls the CONSOLE
    // arm has already refused for their NUMBER OF ARGUMENTS (stdlib §2.1's
    // overload set: `Write` takes exactly one argument, `WriteLine` takes
    // zero or one). The §22.5 binder for built-ins
    // (`ExprTC::checkBuiltinNamedArgs`) reads the ONE parameter table's rows
    // for the EXACT argument count, so a call the console arm refused
    // carries NO row — and the binder answered its own "the compiler carries
    // no parameter names for it at N argument(s)" limitation on top of the
    // console arm's refusal. TWO diagnostics for ONE call, where the USER
    // path draws one.
    //
    // The limitation sentence is also FALSE there: `Console.Write` DOES carry
    // the declared §22.5 name `value` (the one-argument row), so the
    // sentence reads as a claim about the MEMBER when it is a claim about the
    // two-argument FORM only.
    //
    // So where the console arm has refused the number of arguments, the §22.5
    // binder STANDS DOWN — as at a user method, where the arity refusal and
    // the §22.5 binding are the same gate.
    std::vector<const ast::CallExpr*> consoleArityRefused_;
    // fix #6882 (§22.5, §22.6, stdlib §2.1, v0.377): has the console arm
    // already refused this call's number of arguments?
    bool consoleArityAlreadyRefused(const ast::CallExpr& ce) const {
        for (const ast::CallExpr* c : consoleArityRefused_)
            if (c == &ce) return true;
        return false;
    }
    // fix #6782 (§7, §7.4, v0.340): the nullness-only report both checks
    // share: `arg` is the `null` literal or nullable after §7.4 narrowing
    // (readonly fields included). Never a type check.
    void reportBuiltinArgIfNullable(const ast::Expr* arg, const std::string& what);
    // fix #7621 (§7.4, §22.6, v0.350): publish a narrowed nullable-value read at
    // a declared non-nullable built-in position so codegen extracts the payload.
    void publishNarrowedBuiltinArg(const ast::Expr* arg);

    // The BUILTIN CALL ADMISSION GATE — the anchor's ONE resolver (campaign 2,
    // `builtin-call-admission`). A call to a built-in member is resolved
    // against the ONE built-in parameter table (`common::kBuiltinParams`):
    // its ARITY, its §5.1 conversions, its §7.3 nullability and its §22.5
    // named-argument binding. When no candidate is reachable the call is a
    // compile error with no candidates cited (§22.6) and ONE diagnostic says
    // so, naming the declared form the argument misses.
    //
    // A check that already spoke about this call has the first word: the
    // gate stands down rather than adding a second diagnostic to the same
    // call.
    // per §22.6 / §5.1 / §7.3 / §22.5, stdlib §9.1-§9.5, §2.5, §2.6
    void checkBuiltinCallAdmission(const ast::CallExpr& ce);
    // fix #7999 (stdlib §3.2, §4.14, §4.15, §5.1, v0.350): the §5.1
    // admission gate for a built-in member whose declared parameter is a
    // BYTE SPAN — stdlib §3.2's `Encoding.GetBytes(s, destination:
    // Span<byte>)`. The declared type is read out of the ONE built-in
    // parameter table (the `kinds` column) and the shared admission test
    // (`builtinArgAdmitsKind`) answers the §5.1 question at that position.
    // The reach is this one row-family: the `Encoding` head and the
    // two-argument `GetBytes`.
    void checkBuiltinByteSpanArgAdmission(const ast::CallExpr& ce);
    // fix #7200 (stdlib §2.12 / §6.7, §5.1, v0.376): the §5.1 admission
    // gate for the built-in STATIC heads whose declared parameter types no
    // other gate owned — stdlib §2.12's `BitConverter` family and stdlib
    // §6.7's `Task.Delay`. The declared type of each position is read out of
    // the ONE built-in parameter table (the `kinds` column) and the shared
    // admission test (`builtinArgAdmitsKind`) answers the §5.1 question at
    // that position — identity, widening and the value-based constant
    // narrowing alike.
    void checkBuiltinStaticDeclaredParams(const ast::CallExpr& ce);
    // fix #11466 (stdlib §6.7, §22.5, §22.6, v0.377): the ARITY of a `Task`
    // static factory. The declared forms are read out of the ONE built-in
    // parameter table (`kBuiltinParams`, the rows fix #11466 transcribed from
    // stdlib §6.7's class block) at EVERY arity, and the call's argument
    // count is matched against each form's arity range; a count no declared
    // form takes is a compile error, refused with the SHARED §22.5 binder's
    // own sentence — the one a USER method call draws for the same mistake.
    void checkBuiltinTaskCallArity(const ast::CallExpr& ce);
    // Is the argument at `p` admissible at a parameter whose DECLARED type
    // is `kind`? `std::nullopt` means "this position is not the admission
    // question" (an untyped argument, a discard, or a `ref`/`out` slot).
    //
    // `declared` is the position's DECLARED TYPE SET (fix #8012) — the named
    // types stdlib declares at that position, for the positions the table's
    // `kinds` bit set cannot spell. `DeclaredType::None` means the table
    // carries the opinion (its `kinds` bit set) and this gate asks about it.
    // `recoveredTy` is the argument's STATIC TYPE when sema recorded none
    // (fix #7304 — the `this` / `base` spelling, which the resolver leaves
    // untyped). Null means "no recovery", and the position keeps its
    // "no opinion" answer.
    std::optional<bool> builtinArgAdmittedAt(const ast::CallExpr& ce,
                                             std::size_t p,
                                             std::uint32_t kind,
                                             BuiltinDeclaredType declared,
                                             const TypeRef* recoveredTy = nullptr);
    // fix #7304 (spec §12.3, §26.1, §5.1, §22.6, v0.355): the STATIC TYPE of
    // a `this` / `base` spelling, which the resolver deliberately leaves
    // UNRESOLVED ("Slice 3b ... leave them unresolved" —
    // ExprTypecheck_Exprs.cpp). `std::nullopt` means the spelling has no
    // recoverable type at this position (a `this` outside a member body, a
    // `base` in a class with no base class).
    //
    // `this` names the ENCLOSING TYPE (§12.3, §9.4 for a value kind,
    // §26.1 for an extension block's receiver); `base` names the BASE CLASS
    // (§12.3). Neither is a `string`, so a built-in member that declares a
    // `string` parameter (stdlib §9.1-§9.5) reaches no candidate at such an
    // argument (§22.6).
    std::optional<TypeRef> implicitReceiverType(const ast::Expr* e);
    // fix #8130 (spec §12.3, §22.8, §5.1, §22.6, v0.355): the STATIC TYPE
    // of a `this` / `base` ARGUMENT at a built-in call, recovered — but only
    // where the SPELLING is legal at this position. In a static member
    // (§12.3) and in a field initializer (§22.8) the compiler already
    // refuses the spelling itself, with its own diagnostic; recovering a
    // type there would let a second gate speak about a call that has
    // already been refused.
    std::optional<TypeRef> admissibleImplicitReceiverType(
        const ast::Expr* e);
    // Is the argument admissible at a parameter whose DECLARED type is
    // `kind`? §5.1's identity and widening, then §5.1's constant narrowing.
    // `kBPTAny` (no type opinion) and `kBPTOut` (an `out` slot) admit
    // everything — a table that has not been transcribed yet must not cost a
    // false rejection.
    bool builtinArgAdmitsKind(const ast::Expr* argExpr, TypeRef* argTy,
                              std::uint32_t kind);
    // fix #7521 (stdlib §9.6, §5.1, §26.5, v0.355): does the argument's type
    // reach `IEnumerable<char>` — the DECLARED type of stdlib §9.6's
    // `Trim(chars: IEnumerable<char>): string`?
    //
    // §5.1's reference conversions ("a type to an interface it implements or
    // conforms to"), asked of the argument's own type and answered from the
    // ONE §26.5 builtin-conformance table (`collectBuiltinAncestorInstantiationsOf`
    // — the table `checkAssignable`'s own §12.9 variance check consults), so
    // this gate and the general §5.1 machinery cannot disagree about a
    // builtin collection.
    //
    // Admitted: a `string`; the LAZY LINQ sentinel (stdlib §5) whose element
    // type is `char`; and any builtin collection or collection interface
    // whose `IEnumerable<T>` instantiation has element type `char`
    // (`Array<T>`/`Set<T>`/`Stack<T>`/`Queue<T>`/`LinkedList<T>`/
    // `SortedSet<T>` and the owning variants, and the `IEnumerable<T>`/
    // `ICollection<T>`/`IReadOnlyCollection<T>`/`IReadOnlyList<T>`/`IList<T>`
    // heads).
    //
    // NOT admitted: the SPAN family (spec §29.2's "Why these sources bypass
    // the protocol" — the span records implement no interface, so an
    // `ArraySpan<char>` is not an `IEnumerable<char>`), and a USER type
    // (the §26.5 table is the builtin one).
    bool builtinArgIsEnumerableCharSource(const TypeRef* argTy);
    // Is the CALL admissible against this declared form?
    bool builtinFormApplicable(const ast::CallExpr& ce,
                                const common::BuiltinParamForm& form);

    // fix #3398 (spec §22.5 "Optional parameters and named arguments",
    // v0.283; stdlib §1 Conventions — *Window parameters*; §9.6; §3.2):
    // §22.5 BINDING for a call to a BUILT-IN member.
    //
    // The hole this closes. §22.5's binder ran for a user-declared callee
    // (`checkCallArity` → `bindArgsToParams`) and, since #3178, for an
    // imported one (`checkImportedCallArity` over the same binder). A
    // built-in member has NO `MethodSymbol` at all, so neither ran and the
    // argument NAME was discarded outright: every argument bound
    // POSITIONALLY, any name was accepted, and a reordered named call
    // silently computed a different value than the identical call on a
    // user-declared method — `"hello world".Remove(length := 6,
    // startIndex := 5)` compiled clean and evaluated `Remove(6, 5)`,
    // printing `"hello "` where §22.5 requires `"hello"` (#3398). That is a
    // wrong-answer bug, not only a missing-rejection bug.
    //
    // The rule applied here is `bindArgsToParams`'s — the SAME binder, over a
    // `FormalsView` of the parameter names `common::builtinParamNameCandidates`
    // carries — so the four §22.5 violations (unknown parameter name, a
    // parameter bound twice, a positional argument after a named one, a
    // required parameter left unsupplied) draw the same diagnostic strings a
    // user-declared callee draws. No second copy of the rule; the built-in
    // path only supplies the formals the registry now holds.
    //
    // TWO REJECTIONS this adds that a user-declared callee does not take, both
    // stated as implementation limitations rather than language rules:
    //
    //   1. A named argument on a built-in member the registry carries no
    //      names for is REJECTED. Rejecting an unknown name needs a COMPLETE
    //      name list for that member, so a partial table must either fall
    //      back to today's permissive positional binding or reject — and a
    //      loud rejection beats a wrong value.
    //   2. A named argument that binds to a parameter OTHER than its own
    //      position is REJECTED even where the names are known. §22.5 admits
    //      the reorder, but honouring it needs codegen to lower a built-in
    //      call through the binding rather than through `ce.args[i]`, while
    //      §22.5's *Evaluation order* forbids buying that by permuting the
    //      argument list (supplied arguments evaluate in call-site textual
    //      order). Reordering support is #3423; until it lands the call is
    //      rejected, never mis-evaluated. Widening the table past `string` /
    //      `Encoding` — and making its lookup overload-aware — is #3424; the
    //      `new T(...)` twin, still unfixed, is #3425.
    //
    // `calleeSym` is the call's resolved callee symbol. A non-null one means
    // the call is NOT a built-in member access — a user or imported method
    // (including an EXTENSION method on a built-in receiver, §26.5, which
    // resolves to a real `MethodSymbol` and whose named arguments
    // `checkCallArity` already binds) — and this check does not claim it.
    // per §22.5 / stdlib §1 / §9.6 / §3.2, fix #3398
    void checkBuiltinNamedArgs(const ast::CallExpr& ce, Symbol* calleeSym);

    // §7 / stdlib §4.x (#2582): the COLLECTION twin of #2315. A builtin
    // collection instance method that declares a NON-nullable `item: T` /
    // `query: T` / `key: K` parameter (Array<T>.IndexOf/Contains/Remove/
    // LastIndexOf/Insert, Set<T>/SortedSet<T>.Add/TryAdd/Contains/Remove,
    // Stack<T>/Queue<T>.Push/Enqueue/Contains, LinkedList<T>.AddFirst/
    // AddLast/AddBefore/AddAfter/Find/Contains/Remove, Dictionary<K,V>/
    // SortedDictionary<K,V>.ContainsKey/Contains/Remove, OwningDictionary<
    // K,V>.PopValue/TryPopValue, OwningSet<T>.Take/TryTake) has no
    // MethodSymbol — these are synthetic Named TypeRefs with no user
    // TypeSymbol — so the ordinary checkCallArity → checkArgsAgainstParams
    // → checkAssignable path never fires. An un-narrowed `int?` (or `T?`)
    // argument was silently accepted and reached codegen, where the
    // equality-compare lowering tripped an LLVM ICmpInst assertion
    // (`ICmpInst::AssertOK`: operand-type mismatch, exit 134 — there is no
    // runtime null guard to mask the type error here). A user
    // `method Take(x: int)` with the identical signature correctly rejected
    // it (§7), so the two paths disagreed. Run the SAME §7/§12
    // assignability check the user-method path runs against the
    // instantiated element/key type `recvTy->genericArgs[0]`, so a builtin
    // collection call rejects an un-narrowed `T?` exactly as a user method
    // does. The §7.4 narrowing exception (a `T?` proved non-null by a
    // null-check IS assignable) lives inside checkAssignable, which this
    // reuses. Only INSTANCE calls on the builtin collection families are
    // covered: the gate requires a Named TypeRef with no user `declaration`
    // and a recognized collection head name, which excludes static calls
    // and user types (a user `method IndexOf(item: T): int` has a
    // MethodSymbol → checkCallArity already ran). The owning family's
    // `owned item: T` mutators (Add/Push/Enqueue/Insert/AddFirst/…) carry
    // a §22.3 `owned` modifier at the call site and are skipped per that
    // section (their nullability is governed by §22.3, not §7); the
    // owning-family `Contains`/`IndexOf`/`Find`/`Take`/etc. take a PLAIN
    // borrow `item: T`/`query: T` and ARE covered. Null-conditional calls
    // (`coll?.IndexOf(n)`) have a NullCondMemberExpr callee (not a
    // MemberAccessExpr) and are not reached — filed separately.
    void checkBuiltinCollectionCallArgs(const ast::CallExpr& ce);

    // fix #8260 (§17.5, stdlib §4 *Equality search*, §14.2): the `in`
    // operator's ADMISSION at a COLLECTION-INTERFACE receiver is the
    // `Contains` CALL's admission there — `x in c` IS `c.Contains(x)`, and
    // stdlib §4 states the rule for the operator too ("There the call is a
    // compile error, `x in xs` (language spec §17.5) and a method reference
    // formed over the member (language spec §27.6) included").
    //
    // The gate is the SAME pair the `Contains` call consults —
    // `linqHashableGateApplies` (WHICH condition governs: §4's first-kind
    // `Equals` at the §4 equality-search heads `ICollection` / `IList`, §5's
    // `T: hashable` at the others) and `linqOperatorCheck` (the check itself,
    // with the matching wording) — so the two spellings can never drift: a
    // function element is ADMITTED at an `IList` receiver (as
    // `lst.Contains(f)` is, #7598) and REFUSED at an `IReadOnlyList` one
    // (as `rol.Contains(f)` is).
    //
    // `colName` is the receiver's head name; `elemTy` its element type.
    // Returns true when the operand is admitted (and reports the diagnostic
    // when it is not).
    bool checkInOperatorContainsAdmission(std::string_view colName,
                                          const TypeRef* elemTy,
                                          SourceLocation loc);

    // §7 / stdlib §3.3 (#2581): the ReadOnlyStringSpan twin of #2315. A builtin
    // ReadOnlyStringSpan instance method (IndexOf/Contains/StartsWith/EndsWith/
    // SequenceEqual, stdlib §3.3) declares NON-nullable `string`/`char` operands
    // but has no MethodSymbol (it is synthetically typed in the CallExpr block
    // at L6419), so checkCallArity → checkArgsAgainstParams → checkAssignable
    // never fired. #2315's gate keys on a Primitive-String VALUE receiver
    // exprType, which excludes the Named ReadOnlyStringSpan receiver, so the
    // span path was left open and an un-narrowed `string?`/`char?` was silently
    // accepted. This helper mirrors the user-method path against the §3.3-declared
    // non-nullable char/string kinds; the ReadOnlyStringSpan-Named operand
    // overload is not a primitive slot and is not covered here.
    void checkBuiltinSpanCallArgs(const ast::CallExpr& ce);

    // §7.1 / §7.4 / §23.4 (#2619): the INDEX-ARGUMENT twin of the CallExpr §7
    // gates above, and the generalization of #2613 (which closed this hole for
    // the single `ReadOnlyStringSpan` receiver). §23.4: "An indexer is a
    // property whose name is replaced by `[parameters]`" — an index argument is
    // therefore a parameter pass, and §7.1 states the compiler "enforces the
    // distinction at every assignment, parameter pass, and return". NO indexer
    // path in sema ran that check: the builtin receivers (Array<T>, string,
    // Dictionary<K,V>, the span/buffer families, inline arrays) are synthetic
    // Named/Primitive TypeRefs with no MethodSymbol, and the USER-declared
    // indexer path — which DOES resolve a PropertySymbol, so the
    // no-MethodSymbol explanation never applied to it — did not check its
    // arguments either. An un-narrowed `int?` index was silently accepted and
    // reached codegen, which emitted malformed IR (`SExt only operates on
    // integer`, `GEP indexes must be integers`, `Call parameter type does not
    // match function signature`) — an internal compiler error where §7 asks
    // for a clean diagnostic. Called once per IndexExpr, after every receiver
    // family has been typed (so a user indexer's resolved PropertySymbol is
    // already attached to the node by #2530). See the definition in
    // ExprTypecheck_Exprs.cpp for why it cannot false-reject.
    void checkIndexArgNullability(const ast::IndexExpr& ix, const ast::Expr& e,
                                  TypeRef* recvTy);

    // fix #7064 (§23.4 / §5.1 / stdlib §4.4, v0.343): the INDEX-ARGUMENT TYPE
    // twin of the §7 nullability check above — the question
    // `checkIndexArgNullability`'s own header declines to open ("a type
    // MISMATCH between an index argument and a declared parameter is a
    // different question this fix does not open").
    //
    // §23.4: "An indexer is a property whose name is replaced by
    // `[parameters]`" — an index argument is therefore a PARAMETER PASS, and
    // §5.1 governs the conversion at that pass exactly as it governs
    // `Add(key: K, …)`. stdlib §4.4 declares `Array<T>`'s indexer as
    // `public property [i: int]: T`, and every other int-indexed builtin
    // (the list interfaces §4.1/§4.2, `OwningArray<T>` §4.5, the buffer and
    // span families §4.14, the array-backed spans §4.15, `FrozenArray<T>`
    // §4.19, `ReadOnlyStringSpan` §3.3) declares the same `int` parameter.
    //
    // Before this check the index argument's type was never consulted at the
    // index position: a `double`, `string`, record or class index compiled and
    // reached codegen, where it produced malformed IR ("SExt only operates on
    // integer"), and a `long` or `bool` index compiled and ran. Called once
    // per IndexExpr, right after `checkIndexArgNullability`, so both checks
    // see the same receiver typing and the same resolved indexer symbol.
    void checkIndexArgTypes(const ast::IndexExpr& ix, const ast::Expr& e,
                             TypeRef* recvTy);

    // fix #7064 (§23.4, v0.343): the DECLARED index-parameter type of a
    // resolved indexer PropertySymbol — the k-th parameter's declared type,
    // substituted against the receiver's concrete generic arguments (§14.1 /
    // §14.2). Reads a LOCAL indexer through its `ast::PropertyDecl` and an
    // IMPORTED one through the reconstructed `ParameterSymbol`s (#2414's dual
    // read), exactly as `checkIndexArgNullability` did; factored out so the
    // §7 nullability check and the §5.1 type check cannot disagree about
    // what an indexer declares. Returns null when the parameter type is not
    // knowable (no indexer, no such parameter, an unresolved declaration).
    TypeRef* declaredIndexerParamType(PropertySymbol* ps, std::size_t k,
                                      const ast::Expr* target);

    // fix #9230 (§27.3 / §22.6 / §23.4 / §5.1, v0.359): the §27.3 ADMISSION
    // check at an INDEX position — the indexer twin of the METHOD path's own
    // check (the lambda arm's "lambda body's returned value" diagnostic).
    //
    // `declared` is the bound indexer's DECLARED index-parameter type at this
    // position; `arityCandidates` is the number of ARITY-MATCHING indexer
    // candidates on the receiver's frontier. The check is silent when the
    // receiver declares an OVERLOAD SET of them (the resolution's pick then
    // governs, §22.6) — the indexer twin of #6161's `isSoleNamedCandidate`.
    //
    // Called from `checkIndexArgTypes`, once per IndexExpr, after the receiver
    // has been typed and the indexer resolved.
    void checkIndexerLambdaArgAdmission(const ast::LambdaExpr& lam,
                                        const TypeRef* declared,
                                        std::size_t arityCandidates);

    // fix #11621 (§38.1, v0.387): `move x` over the lambda's own binding is a
    // redundant marker where its return announces the transfer.
    void checkRedundantMoveOnLambdaReturns(const ast::LambdaExpr& lam,
                                           bool returnsOwned,
                                           const TypeRef* declaredRet);

    // fix #2758 (§23.5, v0.241): "Index arguments are **positional-only**. The
    // named-argument form (`Identifier :=`, §22.5) is not admitted at an index
    // position — a compile error naming this rule." An IndexExpr's indices
    // share the call ArgList grammar (A.7 PrimarySuffix `[ ArgList ]`), so
    // `d[key := "k"]` PARSES; every consumer then maps `indices[k]` to
    // `indexerParams[k]` POSITIONALLY and the name is silently dropped. Called
    // from visitChildren's IndexExpr arm — once per node, before any receiver
    // family has been resolved, because the rule is a property of the index
    // ARGUMENT alone and holds for a receiver whose type never resolves.
    void checkIndexArgsPositional(const ast::IndexExpr& ix);

    // fix #2994 (§17.7 "Standard-library builtins have a closed constructor
    // surface", v0.241): `new T(...)` on a standard-library builtin resolves
    // only against a DECLARED constructor, never against a compiler-supplied
    // fallback. Called for every NewExpr — the explicit `new T(...)` form from
    // the NewExpr typing arm, and the §17.7 `new()` shorthand from the two
    // sites that give the shorthand its target type (a field initializer and a
    // typed local declaration), since those are the same construction with the
    // type taken from context. See the definition for the two arms and for why
    // §14.2's generic-body `new T()` ≡ `default(T)` equivalence is untouched.
    void checkBuiltinClosedConstructorSurface(const ast::NewExpr& ne);

    // fix #2994: is `name` a generic type PARAMETER of the enclosing method or
    // type? A type parameter resolves to a Named TypeRef with a null
    // declaration — exactly the shape a reserved builtin has — so a body
    // writing `new T()` under `where T: new()` is indistinguishable from
    // `new Guid()` by TypeRef shape alone. Consulted so a type parameter that
    // SHADOWS a builtin name (`class Box<Guid>`) is never claimed by the
    // closed-surface arms. Mirrors the §14.1 (#992) detection in the NewExpr
    // arm.
    bool isEnclosingGenericTypeParamName(std::string_view name) const;

    // §2.5 / §22.7 (issue #328 FINDING [7] B): check `new ImportedT(args)`
    // against an imported type's reconstructed constructor signatures (no
    // ast::ConstructorDecl; ParameterSymbol resolved types). Single-ctor,
    // all-positional case; overloads/named args deferred.
    // Rank `binders` (null: the primary constructor) for a `new` of an imported
    // type and publish the winner with its §22.5 binding (#11104).
    std::vector<ConstructorSymbol*> importedNewBinders(const ast::NewExpr& ne,
                                                       const TypeSymbol& t);
    // Refuse a `new` whose constructor has no body here to instantiate.
    void reportConstructorBodyNotExported(const ast::NewExpr& ne,
                                          const TypeSymbol& t);
    void resolveImportedNew(const ast::NewExpr& ne, TypeSymbol* t,
                            const std::vector<ConstructorSymbol*>& binders);
    void checkImportedNewExprArgs(const ast::NewExpr& ne, TypeSymbol* t,
                                  const std::vector<ConstructorSymbol*>& ctors);

    // §17.1: postfix `.` member access. The target's type determines
    // the lookup scope. For now we handle `this.member` (lookup in the
    // current type) and `<expr>.member` where the expression has a
    // resolved Named or Primitive-Object type. Generics and inherited
    // members from base types are deferred to a later slice.
    // The TypeSymbol a member-access target denotes (for `.` and `?.`):
    // `this`/`base` keywords, then the target's exprType, then a fallback
    // through its exprSymbol (local/parameter declared type, or a type name
    // for static access). Returns null when it can't be determined.
    TypeSymbol* memberTargetType(const ast::Expr* target);

    void resolveMemberAccess(const ast::MemberAccessExpr& ma);
    // fix #7970 (§26.5 rule 1, §22.6, stdlib §2.5-§2.7, v0.350): the
    // member-access resolution with §26.5 rule 1 COMMITTED for the built-in
    // value records (a name the receiver's declared type declares as an
    // instance member blocks extensions by that name, at any arity), plus the
    // rule-1 "the committed instance lookup then fails" refusal for a declared
    // ARITY-0 member called with arguments. Defined in
    // ExprTypecheck_Exprs.cpp, beside the expression visitor that calls it.
    void resolveMemberAccessWithRule1(const ast::MemberAccessExpr& ma);
    // fix #7661 (stdlib §2.5-§2.7, §3.1, v0.350): the closed member surface
    // of the by-name built-ins (DateTime, TimeSpan, DateOnly, TimeOnly, Guid,
    // Random, StringBuilder), asked for every receiver spelling.
    std::string_view builtinClosedRecordHead(const ast::Expr* target);
    // fix #9244 (§26.5 rule 2, §2, §12, v0.361): `objectHeadByMatcher` replaces
    // the `Object` head's NAME over-approximation with the §26.5 matcher
    // itself, so the head is a candidate only for a receiver that REACHES
    // `Object`. It is OFF by default — the closed-surface check over-
    // approximates on purpose (a refusal must never claim an applicable block
    // absent) — and ON for the built-in console-stream check, and there only
    // for the two console-stream classes (`TextReader` / `TextWriter`), whose
    // value carries no `Object` view to dispatch through.
    bool anyExtensionAppliesToBuiltin(const TypeRef* recv,
                                      std::string_view head,
                                      std::string_view name,
                                      bool* importedBlockApplies = nullptr,
                                      bool objectHeadByMatcher = false);
    std::string builtinClosedRecordMemberReason(const ast::Expr* target,
                                                std::string_view mbr);
    // fix #10530 (§26.5 rule 2, §27.6, §8.1, stdlib §6.1 / §8.1, v0.361):
    // the UNKNOWN-MEMBER refusal for a DECLARATION-LESS built-in receiver —
    // the general form of the closed-surface check above, which that check
    // reached only for its seven whitelisted heads. Defined in
    // ExprTypecheck_Exprs.cpp, beside the surface tables it reads.
    std::string builtinUnknownBuiltinMemberReason(const ast::Expr* target,
                                                   std::string_view mbr);
    // fix #10530 (§26.5 rule 2, §27.6, §7.5 rule 2, v0.361): the CHECK that
    // draws the reason above — the LAST refusal asked about a member access,
    // so a head whose refusal another check already draws keeps that check's
    // diagnostic. Both spellings (`.` and `?.`) ask it, and both ask it AFTER
    // their own console-stream check (#9323 / #9223).
    void checkUnknownBuiltinMemberAccess(const ast::MemberAccessExpr& ma,
                                         std::size_t errorsBefore);
    void checkUnknownBuiltinMemberAccess(const ast::NullCondMemberExpr& nm,
                                         std::size_t errorsBefore);
    // fix #10530 (§26.5 rule 2, §27.6, v0.361): the DEFERRED refusal, asked
    // by the CALL layer AFTER its own per-instance member diagnostics — so a
    // head whose refusal the call layer draws keeps that (richer) diagnostic
    // and this generic one does not double up at the same site.
    void checkUnknownBuiltinMemberAtCall(const ast::CallExpr& ce,
                                         std::size_t errorsBeforeCall);
    void checkBuiltinClosedRecordMember(const ast::MemberAccessExpr& ma,
                                        std::size_t errorsBefore);
    // fix #9184 (stdlib §2.1 / §7.4, §26.5 rule 2, v0.359): the closed
    // member surface of the built-in console stream property reads
    // (`Console.In` — a `TextReader`; `Console.Out` / `Console.Error` —
    // `TextWriter`s), asked for every receiver spelling. Defined in
    // ExprTypecheck_Exprs.cpp, beside the expression visitor that calls it.
    void checkConsoleStreamMemberAccess(const ast::MemberAccessExpr& ma,
                                        std::size_t errorsBefore);
    // fix #9223 (§26.5 rule 2, §7.5, v0.359): the SAME check for the
    // NULL-CONDITIONAL spelling (`x?.M`), which is a different AST node with
    // its own resolver — §26.5 rule 2 reads a `?.` receiver "at its
    // underlying non-nullable type", so the two spellings of ONE member may
    // not disagree about whether it exists.
    void checkConsoleStreamMemberAccess(const ast::NullCondMemberExpr& nm,
                                        std::size_t errorsBefore);
    // The shared core of the two spellings above: the access's TARGET
    // expression, the access's NAME, and the access node itself (for the
    // diagnostic's location).
    void checkConsoleStreamMemberAccessOn(const ast::Expr* target,
                                           std::string_view member,
                                           const ast::Expr* access,
                                           std::size_t errorsBefore);
    // per §27.6 (v0.338; #5814): a method reference's explicit type-argument
    // list substituted into the formed function type.
    TypeRef* applyMethodRefTypeArgs(const ast::MemberAccessExpr& ma,
                                    const MethodSymbol& ms, TypeRef* ft);
    TypeRef* substituteMethodRefTypeArgs(
        const std::vector<std::unique_ptr<ast::Type>>& targs,
        const MethodSymbol& ms, TypeRef* ft);

    // §2.7 (v0.307) / fix #5012, #5013: does `headExpr` denote the builtin
    // `System.Threading.<clsName>` class through a QUALIFIED
    // (`System.Threading.<clsName>`) or ALIASED (`<alias>.<clsName>` under
    // `import System.Threading as <alias>;`) spelling? `System.Threading`
    // is a stdlib pseudo-module with no real loaded artifact
    // (ctx_.importedTypesOf("System.Threading") is always null), so the
    // general §2.2/§2.7 machinery in resolveMemberAccess (partialModulePaths_
    // / sourceImports_, which only track real imported-module metadata)
    // never recognizes it; this is the narrow additional case for the two
    // builtin class names that have a static-dispatch special case
    // elsewhere in this file (`Task`, stdlib §6.7; `CancellationToken`,
    // stdlib §6.1). Guards against the two shadowing pitfalls named in
    // #5012/#5013: a user module `System.Threading.Tasks` (plural) never
    // matches, because it requires the immediate qualifier to be exactly
    // `System.Threading` (member == "Threading"); and a local declaration
    // that shadows `System` or the alias name (`!lookupName(...)`) is
    // preferred over the builtin per §2.7 rule 1 ("local scope ... before
    // import aliases").
    bool isQualifiedBuiltinThreadingHead(const ast::Expr* headExpr,
                                         std::string_view clsName);

    // fix #4698 (§2.2, v0.313; §2.7 rule 1): `Alias.Builtin.Member` where
    // `Alias` is an unshadowed import alias of the module that declares the
    // compiler-built-in `Builtin` (`D.Stopwatch.StartNew()` under
    // `import System.Diagnostics as D;`). Built-ins have no exported
    // TypeSymbol in their module, and the static-call classification in sema
    // and codegen keys on the bare head identifier, so the qualified head is
    // normalized to the bare `Builtin` identifier — the same entity by the
    // §2.2 "additional qualifier, not a rename" rule. `ma`'s TARGET is the
    // node rewritten.
    void normalizeAliasQualifiedBuiltinHead(const ast::MemberAccessExpr& ma);

    // fix #3177 (§14.1 / §2.8.3 rule 4 / §13 / §23 / §7.5, v0.254): the
    // #2884 + #2943 imported-property access declines, asked ONCE for both
    // the `.` and the `?.` spelling (they are distinct AST nodes and only
    // the first carried them). `loc` is the caller-resolved access site.
    void declineUnsupportedImportedPropertyAccess(PropertySymbol* ips,
                                                 SourceLocation loc);

    // per §14.1/§14.2: substitute a member's declared type against the
    // receiver's concrete generic arguments. When a field/property declared
    // with a generic-parameter type (`v: T`) is accessed off a receiver of a
    // concrete instantiation (`b: Holder<Inner>`), the access `b.v` has type
    // `Inner`, not the bare `T`. Returns `declared` unchanged when no
    // substitution applies (non-generic field, missing receiver args, etc.).
    // See issue #361 (D13): without this, `b.v.x` cannot resolve `.x` because
    // `b.v` was typed as the unresolved type parameter.
    TypeRef* substituteMemberType(TypeRef* declared,
                                  const ast::Expr* target,
                                  TypeSymbol* parent,
                                  const std::unordered_set<std::string_view>* excludeNames = nullptr);

    // fix #10022 (§14.1 / §14.2, v0.361): `substituteMemberType` for a member
    // read through the null-conditional `?.` whose receiver is a bare type
    // parameter bound to a GENERIC user interface/class (`where T: IBox<int>`,
    // `e?.Get()`): the member's type is read at the BOUND's own arguments,
    // which the receiver `T` does not carry. Any other receiver is
    // `substituteMemberType`'s own.
    //
    // fix-forward #10112 (§14.2, §7.5, v0.361): `chosenBound`, when
    // given, is the bound the call's overload resolution read the member at
    // (`sema::ifaceBound(&ce)`), and the member is read AT THAT BOUND — the
    // same bound the `.` spelling's result is read at. Null keeps the first
    // bound that has the member.
    TypeRef* substituteNullCondMemberType(TypeRef* declared,
                                          const ast::Expr* target,
                                          std::string_view member,
                                          TypeSymbol* parent,
                                          const TypeRef* chosenBound = nullptr);

    // per §14.1/§14.2 + §A.7 (issue #391): return-target generic
    // type-argument inference. A generic method whose type parameter appears
    // ONLY in the return type (`Create<T>(): T`) cannot have T inferred from
    // arguments, and Bezel has no call-site type-argument syntax (§A.7
    // PrimarySuffix has no `<...>` form), so T must be solved from the call
    // site's *target* type — the same "target type" the spec already uses for
    // collection literals (§15.4) and the `new()` shorthand (§17.7).
    //
    // If `ce` resolves to a generic method with one or more type parameters
    // left unbound by its arguments, this unifies the method's declared return
    // type against `target` to solve them. On success it re-types the CallExpr
    // to the substituted return type and returns true; on failure (no
    // applicable generic method, the params are already bound by arguments, or
    // the return type does not unify with `target`) it returns false and
    // leaves the call's type untouched. `target` may be null, in which case
    // the routine only reports whether the call *needs* inference (via
    // `outNeedsInfer`) without solving anything — the caller uses that to emit
    // the "cannot infer" diagnostic in a no-target context (§15.4 / §17.7:
    // inference is not available for `var` without annotation).
    bool inferReturnTargetTypeArgs(const ast::CallExpr& ce, TypeRef* target,
                                   bool* outNeedsInfer);

    // fix #4895 (§14.5 phase 3 + §15.4, v0.307): true iff the collection
    // literal argument `cl` at a generic-method parameter position actually
    // binds the method's type parameter named `tpName`. A literal binds T
    // only when its elements share a single DETERMINED type — the element
    // type is what unifies with the parameter's element type and
    // substitutes in for T. Heterogeneous elements (`["s", new A()]`),
    // empty literals, dictionary literals (`[k: v]`), and elements whose
    // typecheck cascaded to Error all leave T unbound.
    bool collectionLiteralBindsTypeParam(const ast::CollectionLiteralExpr& cl,
                                         std::string_view tpName);

    // fix #4895 rework-redo (§14.5 + §15.4, v0.307): true iff the literal's
    // elements do not all share a single TypeRef (heterogeneous elements).
    // Empty literals and dict-form literals return false (not
    // heterogeneous — no element to coerce, or different slots entirely);
    // elements that resolved to Error cascade as not-heterogeneous (already
    // failing elsewhere). The heterogeneous-literal classifier catches the
    // silent binder-coercion class (D1 `F(["s", 1], xs: Array<int>)` printed
    // v=4435280) where the binder coerces heterogeneous elements against a
    // type parameter T that another argument has already bound, without
    // checking that the literal's element types actually fit T.
    bool collectionLiteralIsHeterogeneous(
        const ast::CollectionLiteralExpr& cl);

    // fix #10832 (§14.5 phase 3, §2.8.2 clause 2, v0.363): the §14.5
    // phase-3 COLLECTION-LITERAL inference check, as the ONE helper BOTH
    // channels call.
    //
    // §14.5 (v0.363) phase 3: a type argument that no argument binds is a
    // compile error, and the #4895 rework-redo's classifier: a collection
    // literal at a T-mentioning argument position whose elements do not all
    // share a single DETERMINED type can neither BIND T nor be safely
    // coerced against it — so the call is refused with the phase-3 report.
    //
    // THE LOCAL CHANNEL has run this since #4895 (v0.307) — `typeCall`'s own
    // block. The IMPORTED channel did NOT: the same program was refused in
    // one module with the phase-3 report and, across the boundary, with the
    // §5.1 ELEMENT report (the imported channel's own #10821 element check)
    // — a divergence §2.8.2 clause 2 forbids ("An external instantiation
    // behaves identically to a same-module instantiation of the same generic
    // at the same arguments").
    //
    // THE INPUTS. The check needs the callee's own type-parameter names, the
    // callee's DECLARED formal types, and the §22.5 argument-to-parameter
    // binding (a named argument binds the formal it NAMES, whatever its
    // written position — §22.5; the local channel's #10240 fix). The local
    // channel reads the first two off its `ast::MethodDecl` and the third
    // off its own §22.5 binder; the imported channel reads them off the
    // reconstructed `MethodSymbol` (`formalParamResolvedType`) and its own
    // §22.5 binder. `paramToArg` is that binding — the argument index
    // filling each formal (-1 for a defaulted one). `bindingOk` false means
    // the call did not bind at all (§22.5 reports that elsewhere), and the
    // POSITIONAL pairing is used instead — a REJECTED program's diagnostics
    // are then unchanged.
    //
    // Returns true when the check REJECTED the call (the diagnostic is
    // reported here, in the local channel's exact words); the caller returns
    // on a true result.
    bool checkPhase3CollectionLiteralInference(
        const ast::CallExpr& ce,
        const std::vector<std::string_view>& genericParamNames,
        const std::string& calleeName, const std::vector<int>& paramToArg,
        bool bindingOk, const std::vector<const TypeRef*>& formalTypes);

    // Recursive unification of a declared return TypeRef against a concrete
    // target TypeRef, binding any type-parameter names in `paramNames` into
    // `solved`. Returns false on a structural mismatch that prevents solving.
    bool unifyReturnAgainstTarget(
        const TypeRef* declared, const TypeRef* target,
        const std::unordered_set<std::string_view>& paramNames,
        std::unordered_map<std::string_view, TypeRef*>& solved);

    // Build the substituted form of a declared return TypeRef, replacing each
    // type-parameter name in `solved` with its concrete TypeRef. Returns
    // `declared` unchanged when nothing applies.
    TypeRef* substituteReturnType(
        TypeRef* declared,
        const std::unordered_map<std::string_view, TypeRef*>& solved);

    // per §14.1 + §A.7 (issue #391): emit the "cannot infer the type argument"
    // diagnostic when `ce` calls a generic method whose return-only type
    // parameter cannot be solved because the call sits in a no-target context
    // (a bare expression/discard statement, or a `var` without annotation).
    void reportNoTargetInferenceIfNeeded(const ast::CallExpr& ce);

    // fix #8626 (§14.5 phase 3, v0.357): complete the inference `typeCall`
    // deferred for `ce` (see `bareNullTargetPending_`) from the target type
    // `target` of the phase-3 target context `ce` sits in: unify the call's
    // return type — current bindings applied — against the target, require
    // every deferred parameter to be solved, require each bare-`null` body's
    // substituted return slot to admit `null` (§22.6 / §5.1), and re-type the
    // call. Any failure is the phase-3 "cannot infer" error (no target
    // context supplies the parameter) or the §5.1 null-admission error. A
    // no-op for a call with nothing deferred.
    void completeBareNullLambdaFromTarget(const ast::CallExpr* ce,
                                          TypeRef* target);

    // §24: the event visibility fence. Outside the declaring class, an
    // event member's static type is `IEvent<T>` / `IAsyncEvent<T>`, which
    // exposes only `Subscribe`. The producer-side operations `Raise` /
    // `RaiseAsync` / `Add` / `Remove` (and the `+=` / `-=` desugaring) live
    // on `EventSource<T>` / `AsyncEventSource<T>`, the in-class face. Given
    // an event member, the accessed operation name (one of the producer-side
    // names, or `+=` / `-=`), and the access location, this emits a
    // diagnostic when the access is from outside the declaring class. A
    // derived class may use the producer-side face only for a `protected`
    // event declared on a base class (§24). `Subscribe` is never flagged.
    void checkEventVisibilityFence(EventSymbol* es, std::string_view op,
                                   SourceLocation loc);

    // fix #4869 (§17.2 / §27.1.1 / §5.1, v0.307; stdlib §6.5): the handler
    // of an event-subscription form `lhs += h` / `lhs -= h` is the argument
    // of the desugared `lhs.Add(h)` / `lhs.Remove(h)`, whose parameter is
    // `(T) -> ()` (`(T) -> Task` on AsyncEventSource<T>). Checks the
    // already-visited handler `as.value` against that parameter's slot
    // shape given the payload type `payload`. Defined in ExprTypecheck.cpp.
    // fix #4968: `payload` null is a no-payload event (handler `() -> ()`);
    // `isAsync` selects the `Task` return slot, checked only when
    // `asyncKnown`.
    void checkEventSubscriptionHandler(const ast::AssignmentStmt& as,
                                       TypeRef* payload, bool isAsync,
                                       bool asyncKnown);

    // fix #4968 (stdlib §6.5; spec §27.1.1/§27.6, v0.307): the handler check
    // shared by the `+=`/`-=` forms and the direct Subscribe/Add/Remove calls
    // on a plain event. `op` is the operator for the `+=`/`-=` forms and
    // empty for a call; `callee` names the resolved method. Defined in
    // ExprTypecheck.cpp.
    void checkEventHandlerArgument(const ast::Expr* value, TypeRef* payload,
                                   bool isAsync, bool asyncKnown,
                                   std::string_view op,
                                   std::string_view callee);

    // fix #4968: if `callee` is `Subscribe`/`Add`/`Remove` on a plain event
    // (an `event` member, EventSource<T>/AsyncEventSource<T>, or — for
    // `Subscribe` only — IEvent<T>/IAsyncEvent<T>), fill the handler slot's
    // payload (null for no payload), async-ness and whether that is known,
    // and return true. The shared pair is excluded: codegen's #4901 gate
    // owns it. Defined in ExprTypecheck_Calls.cpp.
    bool plainEventHandlerSlot(const ast::Expr* callee, TypeRef*& payload,
                               bool& isAsync, bool& asyncKnown);

    // §13.1 member-visibility enforcement (issue #432). Checks that the
    // member `msym` accessed at `loc` is visible from the current type
    // context `currentType_`. Reports a diagnostic and returns true when
    // access is rejected; returns false when access is allowed (caller
    // continues normally). Handles all four levels:
    //   private   — declaring type only (§13.1).
    //   protected — declaring type + derived types (§13.1).
    //   internal  — same module only; cross-module import → rejected (§13.4).
    //   public    — always allowed.
    // The overload-suppression heuristic (a VISIBLE sibling with the same
    // name → suppress the error, #8303) is applied for private and protected.
    // `receiver` (optional, default null): the dot-call's receiver TypeRef,
    // when known. §26.5 step 1 (v0.183): when supplied and access is
    // rejected, the diagnostic notes a same-named extension that matches
    // `receiver` where one exists (name-blocked by the instance member,
    // never consulted) — see extensionNameBlockedNote.
    bool checkMemberVisibility(const MemberSymbol* msym,
                               std::string_view memberName,
                               SourceLocation loc,
                               const TypeRef* receiver = nullptr);
    // §11.6 / §13.1 (#6727): lexical nesting grant, mutual between a type and
    // the types its body encloses at any depth; siblings excluded.
    bool nestingGrantsAccess(const TypeSymbol* declaring) const;
    // §13.1 (#8303, v0.355): is `msym` VISIBLE from the current type context?
    // The silent twin of `checkMemberVisibility` (same four levels, same §11.6
    // nesting grant): no diagnostic. §22.6 resolves a call over the members the
    // call site can see, so overload-candidate collection filters by this.
    bool isMemberAccessible(const MemberSymbol* msym);
    // §13.1 (#8303, v0.355): `lookupMember` stops at the FIRST same-name
    // method, which may be one the site cannot see. When `found` is such a
    // method and the overload group (`collectHierarchyOverloads`) holds a
    // visible one, returns that visible member instead; otherwise `found`.
    Symbol* preferVisibleOverload(Symbol* found);

    // §7.5 null-conditional member access `x?.M`. Resolves the member on
    // the target's (non-nullable) type exactly like `.`, but the result
    // type is ALWAYS nullable (the access yields null when the target is
    // null). The member's own type is looked up; its nullable form is the
    // expression's type, so member access chains (`a?.b?.c`) resolve.
    void resolveNullCondMember(const ast::NullCondMemberExpr& nm);

    // fix #6070 (§7.5, v0.357): the `?.` SEGMENT's own declared type — the
    // type a suffix to the right of a `?.` is typed at.
    //
    // §7.5 *Evaluation* (v0.357), verbatim: "**The chain is the whole
    // postfix sequence** (grammar A.7's `PrimaryExpr`), its plain `.`, `[ ]`
    // and `( )` suffixes included, and a suffix to the right of a `?.` is
    // typed at the value it meets on the path where it runs — the preceding
    // segment's own declared type, never the nullable type the `?.` gives the
    // chain's result: `s?.Length.ToString()` over `s: string?` calls
    // `ToString()` on an `int`, and the chain is a `string?`."
    //
    // So the segment's own type is NOT the `?.` node's type (which §7.5
    // lifts to nullable unconditionally: "The result type is always
    // nullable") but the DECLARED type of the member the segment names. The
    // answer is therefore the type of the SAME access spelled with `.`:
    // `x?.Y` and `x.Y` name the same member, and §7.5's lift is the only
    // difference between them. This helper resolves that `.` twin — through
    // the SAME resolver (`resolveMemberAccess`), so the two spellings cannot
    // drift apart — over a placeholder carrying the receiver's NON-nullable
    // type (the path where the chain runs).
    //
    // Returns null when the segment names no VALUE member (a method, an
    // unknown name, an untyped receiver): the chain then has no value to
    // continue at, and §7.5's continuation does not apply.
    TypeRef* nullCondSegmentOwnType(const ast::NullCondMemberExpr& nm);

    // fix #6070 (§7.5, v0.357): the CHAIN CONTINUATION — a plain `.` suffix
    // to the right of a `?.` segment (`x?.Y.Z`). §7.5 types that suffix at
    // the segment's own declared type and makes the chain's result `null`
    // when the segment is null.
    //
    // Returns true when the shape IS an admitted §7.5 chain continuation —
    // the caller must then NOT report §7.4's rejection. Returns false for
    // every shape §7.5 does not admit: a parenthesised segment
    // (`(x?.Y).Z` — §7.5: "parentheses end the chain"), a segment whose own
    // declared type is NULLABLE (§7.5: "A segment whose own declared type is
    // nullable needs its own `?.` (or a `!`) before the next suffix, under
    // §7.4"), or a segment that names no value member at all. In the false
    // case the caller keeps §7.4's rejection.
    bool resolveNullCondChainContinuation(const ast::MemberAccessExpr& ma);

    // fix #6070 (§7.5, v0.357): type a CHAIN CONTINUATION CALL — the
    // `x?.Y.Z(..)` spelling. The call is typed by its `.`-spelled TWIN: a
    // synthetic call whose callee is the SAME access spelled with `.`, over a
    // placeholder carrying the SEGMENT's own declared type. So the call is
    // typed exactly as the `.` spelling of the same access over the same
    // value would be (§7.5: "a suffix to the right of a `?.` is typed at the
    // value it meets on the path where it runs — the preceding segment's own
    // declared type"), and the chain's RESULT is the twin's result, lifted
    // to nullable (§7.5: "the whole chain's result is `null`" when the
    // segment is null).
    //
    // Returns true when the call was typed as a chain continuation (the
    // twin's diagnostics, if any, are the call's own).
    bool resolveNullCondChainCall(const ast::CallExpr& ce);

    // #3019 (§9.2/§9.3/§35.7): the use-site gate for a direct
    // `.Equals(...)`/`.GetHashCode()` (or `?.Equals(...)`/`?.GetHashCode()`)
    // call on a record/choice that is not auto-hashable and declares
    // no user `=`/`<>` overloads. Shared by the `.` path
    // (resolveMemberAccess) and the `?.` path (resolveNullCondMember) so the
    // two forms enforce the SAME check: §7.5 evaluates the member normally
    // when the receiver is non-null, so a `?.Equals` on a non-bearing record
    // is the same use-site violation as the `.` form (the gate is on the
    // member's availability, not the receiver's nullness). `targetType` is the
    // receiver's underlying record/choice TypeSymbol (nullable wrapper already
    // unwrapped by the caller); no-op when targetType is null or not a
    // record/choice. `member` is "Equals"/"GetHashCode"; `loc` is the use site.
    // `recvTy` (fix #3906, §35.11, v0.294) is the receiver's OWN resolved
    // TypeRef when the caller has one (`ctx_.exprType` of the receiver
    // expression) — carrying the actual generic arguments of THIS
    // instantiation (`Pair<int>`, not bare `Pair`). When it names the same
    // declaration as `targetType` it is threaded into the choice classifier
    // so an unmarked bare-type-parameter payload is classified against the
    // substituted type per §35.11, not the uninstantiated declaration; a
    // caller with no such TypeRef (or one that does not resolve to
    // `targetType`) leaves the prior bare-declaration behavior unchanged.
    void checkEqualityMemberUseSite(TypeSymbol* targetType,
                                    std::string_view member,
                                    SourceLocation loc,
                                    const sema::TypeRef* recvTy = nullptr);

    // §7.5 / #751: result type of a builtin (string/primitive) RECEIVER's
    // property-like value member (e.g. `string.Length`, `string.IsAscii`) for
    // the null-conditional `x?.M` path. resolveMemberAccess types these via a
    // large inlined intrinsic block keyed on the MemberAccessExpr node, which
    // resolveNullCondMember cannot run — so `x?.Length` was left untyped and a
    // following `??` (lowerCoalesce) silently read 0. Returns the member's
    // NON-nullable result type, or null when unrecognized; the caller lifts it
    // to the nullable form. Only the property-like value members reachable as a
    // bare `?.` access are covered — the numeric-primitive intrinsics
    // (CompareTo, Abs, …) are all METHODS, reached through `?(`
    // (NullCondCallExpr), not this path.
    TypeRef* builtinValueMemberType(const TypeRef* recvTy,
                                    std::string_view member);

    // §17.1 result-type table for binary operators. Slice 3c covers the
    // common cases with no operator-overload resolution: equality and
    // relational ops produce bool; arithmetic / shift / bitwise produce
    // the left operand's type (when the operands type-match); logical
    // ops `and` / `or` produce bool; `??` produces the non-nullable
    // result type of the LHS; range ops produce a Range value (slice 3c
    // leaves Range as Error).
    // §25: the user-defined `static operator <op>` method that applies to a
    // binary expression, if either operand's type (class or record)
    // declares one. `=`/`<>` on classes are excluded (they invoke Equals,
    // §25.2).
    MethodSymbol* findBinaryOperator(const ast::BinaryExpr& be);

    // §25.2 / §12.2 (v0.181, #1562): collect every `operator <token>` overload
    // of the given arity declared on `ts` OR inherited from any of its base
    // classes. A derived-typed operand reaches its base's operators (there is
    // no user-facing upcast that could otherwise reach them); §12.2's per-token
    // no-hiding rule keeps a single inheritance chain duplicate-free. Walks the
    // `baseTypes` chain transitively with a seen-set (cycle-safe).
    std::vector<MethodSymbol*> collectInheritedOperators(TypeSymbol* ts,
                                                         std::string_view token,
                                                         std::size_t arity);

    void typeBinary(const ast::BinaryExpr& be);
    // fix-forward #4807 (§4.6/§3.5/§6.1, v0.307): the body of `typeBinary`.
    // `typeBinary` runs it, then applies the §4.6 string-operand rule for
    // `-`/`*`/`/`/`mod` only where no more specific rule already rejected.
    // `stringArithRuleReached` is set when the body reaches the built-in
    // arithmetic arm's §4.6 position — never on the §25 user-operator path
    // (§25.2: an overload may pair its type with `string`), so the wrapper
    // applies the rule exactly where #4807 originally did.
    void typeBinaryRules(const ast::BinaryExpr& be,
                         bool& stringArithRuleReached);

    // fix #11361 (§15.4 / §15.1.2, v0.377): bind a COLLECTION LITERAL that is
    // an operand of `=` / `<>` to the OTHER operand's type — the §15.4 target
    // type a comparison supplies, so the literal is an inline-array value of
    // the compared array's type and the comparison is the element-wise one
    // two variables already use. Runs §15.4's element-count rule and §5.1's
    // per-element conversion through the ONE collection-literal funnel
    // (`checkCollectionLiteralElementAssignability`). For any other target it
    // refuses a literal that no `Equals` can type (#11319), unless the operator
    // search already reported the expression.
    void bindCollectionLiteralEqualityOperand(const ast::BinaryExpr& be,
                                              bool operatorDiagnosed);
    bool equalityMayTypeLiteral(const ast::Expr* other);

    // fix #11470 (§15.4, §25.2, v0.377): a collection-literal OPERAND of a
    // constraint-dispatched operator is typed against the operator parameter
    // it reaches — §15.4: "A collection literal there is typed against its
    // substituted parameter type" (fix #11319's rule, applied to the §25.2
    // constraint dispatch). `pos` is the literal's operand position.
    void typeCollectionLiteralAtOperatorParam(const ast::CollectionLiteralExpr& cl,
                                              const MethodSymbol* opm,
                                              std::size_t pos);

    // §17.1 result-type table for unary operators (slice 3c).
    // §25: a user-defined unary `operator <op>` (one parameter) declared on
    // the operand's type. Overloadable prefix unary operators are `-`/`~`.
    MethodSymbol* findUnaryOperator(const ast::UnaryExpr& ue);

    void typeUnary(const ast::UnaryExpr& ue);

    // §28.8.1 / §28.11 (issue #423): if `operand` is `coll[i]` whose receiver
    // `coll` has an INTERFACE static type, return the interface type name;
    // otherwise the empty string. `move coll[i]` is admitted only on the
    // enumerated concrete owning receivers (§28.11) — an interface is not one of
    // them — so a non-empty result is rejected by `typeUnary`'s `move` branch.
    std::string moveThroughInterfaceSlotName(const ast::Expr& operand) const;

    // §28.11 / §4.15 (#871): if `operand` is `coll[i]` whose receiver `coll` has
    // a BORROWING-span static type (ArraySpan<T>/ReadOnlyArraySpan<T> — views into
    // a borrowing Array<T> — or any read-only span), return that span type name;
    // otherwise the empty string. Such spans' slots hold borrows with no
    // ownership to transfer, so `move span[i]` is rejected at compile time. The
    // OWNING `Span<T>` (over an `OwningBuffer`) is NOT matched here.
    std::string moveThroughBorrowingSpanSlotName(const ast::Expr& operand) const;

    // §4.14 (#4670-class, l4_14_0010): if `operand` is `buf[i]` whose receiver
    // has an `OwningBuffer<T>` static type and T is value-typed (a primitive,
    // record, enum, value-like or borrow-bearing choice, inline array of
    // values, function value, value builtin, or the unit type — anything
    // whose slot semantics dispatch on the value-presentation arm), return
    // the receiver's display name; otherwise the empty string. Such a slot
    // holds no ownership to transfer: the value-typed `OwningBuffer<T>`
    // presentation stores T directly (no nullability wrapper), so `move`
    // would read a plain value and pretend an ownership transfer happened.
    // Spec §4.14's *Value-typed T* bullet: "`move buf[i]` is not admitted;
    // values are read with the plain indexer and copied at the use site."
    // The class-typed presentation of `OwningBuffer<T>` (slots hold `T?`)
    // IS admitted by `move` and is NOT matched here.
    std::string moveThroughOwningBufferValueElementName(
        const ast::Expr& operand) const;

    // §19.3 / §15.3 (v0.184, #1665): if `operand` is `s[i]` where `s` is a
    // `case`/`when` pattern binding (a LocalSymbol whose `decl` is a pattern
    // `BindingPattern`, not a plain `var`-declared LocalDecl) over a MOVE-ONLY
    // owning-inline-array scrutinee, return the bound name; otherwise the
    // empty string. The binding is a borrow of the scrutinee's value — it
    // does not own the array — so `move s[i]` is rejected at compile time by
    // `typeUnary`'s `move` branch.
    std::string moveThroughBorrowedMoveOnlyArrayBindingName(
        const ast::Expr& operand) const;

    // §19.3 / §15.3 (v0.196, #1745): the whole-binding sibling of the above.
    // If `operand` is a bare identifier `s` naming a `case`/`when` pattern
    // binding (a LocalSymbol whose `decl` is a pattern `BindingPattern`) over a
    // MOVE-ONLY owning-inline-array scrutinee, return the bound name; otherwise
    // the empty string. The binding is a borrow of the scrutinee's value — it
    // does not own the array — so `move s` (moving the WHOLE binding) is
    // rejected by `typeUnary`'s `move` branch, just as `move s[i]` (a single
    // slot) is: laundering the whole borrowed value would duplicate ownership
    // the original scrutinee still holds.
    std::string moveThroughBorrowedMoveOnlyArrayWholeBindingName(
        const ast::Expr& operand) const;

    // §28.3 / §28.8.1 (issue #4284): if `operand` is a read of a non-`owned`
    // FIELD (`recv.f` via MemberAccessExpr, or the bare-identifier implicit
    // `this.f` form), return the field's display name (the bare identifier for
    // the implicit-`this` form, the textual receiver.field for the explicit
    // form); otherwise the empty string. A class-typed field with no `owned`
    // annotation holds a borrow (§28.3: "An unmarked read of a class-typed
    // binding never consumes…"), so `move <field>` is rejected at compile
    // time — accepting it would classify the read as an owned transfer, the
    // program's reclaim-eligibility walk would treat the moved-from slot as a
    // fresh owned value, and disposing both the `move` result and the original
    // owner would free the same backing storage twice (a heap-use-after-free
    // measured in the issue's repro under `--sanitize=address`). The leaf
    // field's `owned` modifier is the single authority here — the receiver's
    // ownership status (a borrow of a non-owned field is also a borrow) is
    // irrelevant; only the field-shape "this slot owns storage" qualifies it
    // for a `move` transfer. The legal forms `move obj.f` / `move this.f` /
    // `move _f` / `move obj.f!` / `move this.f!` / `move _f!` over an
    // `owned`-modified field are NOT matched (the modifier check excludes them),
    // and `move obj.f!` over a STATIC `owned` field is rejected elsewhere by
    // the #2021 receiver classification.
    std::string moveOnNonOwnedFieldName(const ast::Expr& operand) const;

    // §28.8.1 / §22.12 note (h) / K9.4 (v0.350): `move arr[j]` through a
    // `static readonly` owning-inline-array field. Static owned storage -- the
    // slots of such a field -- admits no `move`; only the §22.13 exit pass takes
    // it. Returns the field's spelling (`Registry.Pool` / `Pool`) when `operand`
    // (a `!` peeled) is a slot of one, else the empty string.
    std::string moveThroughStaticOwningArraySlotName(
        const ast::Expr& operand) const;

    // §30.14 / §3.6 (#600): sendability derived-type property.
    // Returns true iff `rt` satisfies the §30.14 sendable table for a
    // Channel<T> element or Domain.Spawn argument/result.
    bool isSendable(const TypeRef* rt) const;

    // §30.14 (#600): true iff the entry argument to Domain.Spawn is
    // capture-free: a static-method-reference (MemberAccessExpr whose
    // target is a TypeSymbol) or a non-capturing lambda (a LambdaExpr
    // whose body references no locals from the enclosing scope).
    // `ownLocalExclusion` (#6284): when false, a local declared inside the
    // lambda body is still a capture outside an interpolation (see
    // CaptureScope::ownLocalExclusion). Only the plain extern callback caller
    // passes false.
    bool isCaptureFreeEntry(const ast::Expr* entryExpr,
                            bool ownLocalExclusion = true,
                            bool receiverIsCapture = false);

    // §30.14 (#6284): the capture walk's scope. `params` holds the symbols
    // the walk treats as declared inside the entry lambda (its own params,
    // and nested-lambda params as the walk descends). A local or parameter
    // whose declaring node lies inside the entry lambda's source range
    // [entryBegin, entryEnd) is declared in the lambda body, so it is not a
    // capture; one declared before the lambda is. Offsets are file-absolute
    // (interpolation sub-parses rebase onto the hole's file position).
    struct CaptureScope {
        std::unordered_set<const Symbol*> params;
        std::uint32_t entryBegin = 0;
        std::uint32_t entryEnd = 0;
        // per §32.8 / #6284: false at the plain extern callback caller, where
        // a plain own-local use stays a capture as on base until #6287 (extern
        // callback invocation segfaults). Interpolated expressions always
        // apply the exclusion there (base never walked them, so an own local
        // inside `$"..."` was accepted); see the InterpolatedStringExpr arm.
        bool ownLocalExclusion = true;
        // per §30.14 (#6285): set once the walk is inside a statement or case
        // arm that the pre-#6285 walk never visited (for, while, try/catch/
        // finally, case arms, throw, discard, yield, and everything beneath
        // them). At the plain extern caller (ownLocalExclusion false) an
        // own-local use is still a capture where base saw it (top level,
        // if, do…end), so base's verdict there is unchanged; in the newly
        // walked statements the own-local exclusion applies.
        bool inNewWalk = false;
        // per §30.14 (#6286): true at a caller whose admission is the
        // Domain.Spawn one (Spawn, SharedEventSource Subscribe, `static event
        // +=`). There the receiver is a borrow of the origin domain, so the
        // receiver keywords `this`/`base` and an instance member read by its
        // bare name are captures. False at the plain extern caller (§32.8),
        // whose receiver rule is not changed by #6286.
        bool receiverIsCapture = false;
    };

    // Helper: does the lambda body (recursively) reference any identifier
    // whose resolved symbol is neither in `scope.params` nor declared inside
    // the entry lambda, and is a local or parameter symbol (i.e. captured
    // from the outer scope)?
    bool lambdaBodyCaptures(
        const ast::LambdaExpr* lam,
        const CaptureScope& scope) const;

    // Walk the given expression tree and check if any IdentifierExpr
    // resolves to a captured local/parameter (see CaptureScope).
    bool exprCaptures(const ast::Expr& e, const CaptureScope& scope) const;
    bool stmtCaptures(const ast::Stmt& s, const CaptureScope& scope) const;

    void visitChildren(const ast::Expr& e);
};

}  // namespace bezel::sema
