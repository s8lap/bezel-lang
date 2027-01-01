#include "sema/TypeResolution_impl.hpp"

#include <algorithm>  // fix #7083: std::sort / std::find — the ambiguity
                       // diagnostic's module list must be deterministic
#include <cstdio>   // send-back #4305: unhandledNullDeclClassConstraintSlot
#include <cstdlib>  // send-back #4305: unhandledNullDeclClassConstraintSlot
#include <vector>   // fix #7083: the colliding modules' names

#include "common/BuiltinRegistry.hpp"  // isBuiltinExceptionName — §31.4 (#2950)
#include "common/OwnershipFacts.hpp"   // isMoveOnlyValueType — §14.4 / §15.3 (#3794)
#include "sema/BuiltinInterfaceAncestors.hpp"  // namedTypeSimpleName — the ONE alias-transparent
                                                // simple-name read (§27.8 / §2.2) — fix #11193
#include "sema/ConstFold.hpp"
#include "sema/ExprTypecheck_impl.hpp"  // isValidRangeElementType / rangeElementTypeName — fix #3247 / §16.3
#include "sema/FieldSymbolAccessors.hpp"  // fieldDeclTypeOf — fix #5082 (§14.6, v0.307)
#include "sema/FrozenArrayElement.hpp"  // §4.19 FrozenArray<T> element restriction — #9238
#include "sema/MemberSignatureKey.hpp"
#include "sema/NestedTypeScope.hpp"  // fix #10702: the §11.6 diagnostic, shared with the `where` clause site
#include "sema/NestedTypeWalk.hpp"  // isNestedWithin (§11.6)
#include "sema/OpenTypeBound.hpp"  // fix-forward #10112: the OPEN-bound §14.2 conformance walk
#include "sema/QualifiedTypeArity.hpp"  // fix #10485: §2.2's arity selection among a module's
                                       // exported types, and Appendix C.1's arity error — the ONE
                                       // rule the expression position applies too (#10446)
#include "sema/SubstArgs.hpp"  // fix #4212: shared generic-substitution walker (§14.1 / §27.8, v0.298)
#include "sema/TypeSpelling.hpp"  // fix #10597: spellTypeRefWithArgs — the §14.2 bound
                                  // spelling (head AND type arguments)

namespace bezel::sema {

namespace {

// §12.4 (v0.338, #5636): true when the simple name `n` of a built-in base is a
// compiler-known CLASS whose text does not open it to user subclasses, so a
// base-type reference to it in a user class is a compile error. The opened set
// is Encoding, Stream, TextReader, TextWriter (stdlib §1 *Extensibility*) and
// the built-in exception family (§31.4, which includes ContractViolationException
// as an edge of the exception hierarchy table). Interfaces, value types and
// `Object` (every class's implicit base, §8.1) are not reached. Membership is the
// class rows of the builtin class table, which lists every reserved built-in
// class with its module path.
bool isClosedCompilerKnownClass(std::string_view n) {
    // `Object` is every class's implicit base (§8.1) and is not a
    // compiler-known class in this sense; the four OPENED library classes
    // (Encoding, Stream, TextReader, TextWriter) are the shared
    // `isBuiltinOpenBaseClassName` list (stdlib §1 *Extensibility*).
    if (n == "Object" || isBuiltinOpenBaseClassName(n)) return false;
    static constexpr std::string_view kValueShaped[] = {
        "DateTime", "TimeSpan", "DateOnly", "TimeOnly", "Guid", "Range",
        "IntPtr", "UIntPtr", "ExceptionInfo", "JsonOptions",
    };
    for (std::string_view s : kValueShaped)
        if (s == n) return false;
    if (common::isBuiltinExceptionName(n) || common::isBuiltinInterfaceHead(n))
        return false;
    // Stdlib classes with no row in the builtin class table (checked against
    // the section headings of stdlib §2.1-§10: each is a `public class` or
    // `public static class` listing). Static classes cannot be a base at all;
    // they are listed so the rule's population is complete, not left to the
    // table's coverage.
    static constexpr std::string_view kClassesOutsideTable[] = {
        "Task", "OwningTask", "OwningSlotMap", "Locked", "RwLocked", "LockGuard",
        "ReadGuard", "WriteGuard", "ScopeGuard", "BitConverter", "Console",
        "Debug", "Directory", "Environment", "File", "Path", "Json",
        "Interop", "Parallel",
    };
    for (std::string_view s : kClassesOutsideTable)
        if (s == n) return true;
    return !common::builtinClassModulePathOf(n).empty();
}

// The offending TYPE ARGUMENT of a §14.2 constraint, spelled WHOLE — the
// head AND its own type arguments (`Foo<string>`).
//
// fix #10614 (§14.2 *Constraints* / §14.1 *Instantiation and its site*,
// v0.361): the argument's OWN type arguments are part of its identity
// (§14.1), so `Foo<string>` and `Foo<bool>` must not both read `Foo`. The
// tree's ONE speller (`spellTypeRefWithArgs`, src/sema/TypeSpelling.hpp)
// spells it, as it does the §14.2 BOUND on this path (#10597). A reference
// that names NOTHING keeps the "<type>" this path has always used.
std::string typeArgSpelling(const TypeRef* r) {
    std::string s = spellTypeRefWithArgs(r);
    if (s == "?") return "<type>";
    return s;
}

}  // namespace

// v0.168 (#1372): the owning `Owned*` family was renamed `Owning*` (and the
// owning interfaces gained the standard `I` prefix; `GetOwnedEnumerator`
// followed as `GetOwningEnumerator`). When an OLD family name fails to resolve,
// point the user at the new spelling rather than a bare "unresolved type name".
// See rationale §3.9 / the v0.168 changelog. The map is identical to the docs
// sweep / scripts/migrate_owning_rename.py.
static std::string owningRenameHint(std::string_view name) {
    struct Entry { std::string_view oldName; std::string_view newName; };
    static const Entry kMap[] = {
        {"GetOwnedAsyncEnumerator", "GetOwningAsyncEnumerator"},
        {"GetOwnedEnumerator", "GetOwningEnumerator"},
        {"IOwnedList", "IOwningList"},
        {"IOwnedCollection", "IOwningCollection"},
        {"OwnedAsyncEnumerable", "IOwningAsyncEnumerable"},
        {"OwnedAsyncEnumerator", "IOwningAsyncEnumerator"},
        {"OwnedEnumerable", "IOwningEnumerable"},
        {"OwnedEnumerator", "IOwningEnumerator"},
        {"OwnedTaskCompletionSource", "OwningTaskCompletionSource"},
        {"OwnedTask", "OwningTask"},
        {"OwnedArray", "OwningArray"},
        {"OwnedBuffer", "OwningBuffer"},
        {"OwnedDictionary", "OwningDictionary"},
        {"OwnedSet", "OwningSet"},
        {"OwnedStack", "OwningStack"},
        {"OwnedQueue", "OwningQueue"},
        {"OwnedLinkedList", "OwningLinkedList"},
    };
    for (const auto& e : kMap) {
        if (name == e.oldName) {
            return std::string("`") + std::string(e.oldName) +
                   "` was renamed `" + std::string(e.newName) +
                   "` in v0.168 (#1372)";
        }
    }
    return std::string();
}

// stdlib §4.2 / spec §14.4 (v0.306): the index of the OWNED element slot in
// one of the six owning collections' generic-argument lists, or npos when
// `name` is not one of them. Slot 0 is `T` for the list/set/stack/queue
// families; slot 1 is `V` for `OwningDictionary<K, V>` (the key K is
// borrowed and value-like by design, §28.11, and is checked by
// checkHashContainerKeys instead).
//
// fix #2735: hoisted out of the declaration-site `ownedSlot` block below so
// the cross-module instantiation-site walk asks the SAME table. Two hand-typed
// copies of a name list is precisely the skew #2742 was about (one recorder
// taught something four siblings were not) — one definition, two call sites.
//
// `OwningBuffer<T>` / `Span<T>` / `ReadOnlySpan<T>` are DELIBERATELY absent:
// §14.4 names them as explicit exceptions that admit value-typed T, and they
// carry their own §28.11 move-only obligation via
// owningBufferSpanMoveOnlySites_. `OwningTask<T>` is listed (slot 0): the
// §14.4 "Class-only restriction on owning generics" sentence names it with the
// other owning types, so a value-typed written `OwningTask<T>` is rejected by
// the same predicate and diagnostic (spec §14.4, v0.338). The `IOwning*`
// interfaces are the #4305 kNullDeclClassConstraints table's subject, a
// different recorder with a different diagnostic.
static std::size_t owningCollectionOwnedSlot(std::string_view name) {
    if (name == "OwningArray" || name == "OwningSet" ||
        name == "OwningStack" || name == "OwningQueue" ||
        name == "OwningLinkedList" || name == "OwningTask")
        return 0;
    if (name == "OwningDictionary") return 1;
    return static_cast<std::size_t>(-1);
}

// fix #3147 (§14.4 / §28.5 / §2.8.3 rule 4, v0.252; family F12 of the
// imported-symbol seam #3152): the name of the BARE type parameter that is the
// declared type of the `owned` field `fs` — `T` or `T?` — or "" when `fs` is
// not an `owned` field, or its type is not a single-part name.
//
// Both sources in ONE place, which is the whole point: a LOCAL body field's
// type is on its `ast::FieldDecl`; an IMPORTED body field has no AST node at
// all (`ModuleLoader` never assigns `Symbol::decl`) and its reconstructed
// TypeRef rides `SemaContext::importedMemberType`. A bare type parameter has no
// TypeSymbol on either side — `Loader::lookupNamed` cannot resolve `T` — so the
// imported spelling is a Named TypeRef with a null declaration whose
// `importedName` is the parameter name.
//
// A POSITIONAL / primary-constructor field is deliberately NOT this check's
// subject: `posParam` marks it on both sides (an imported one carries a
// synthetic `ast::Param`, #2516), and the AST walk this replaced iterated
// `ast::FieldDecl` members only, so skipping it keeps the local answer
// identical.
static std::string_view ownedBareTypeParamOfField(const FieldSymbol& fs,
                                                  const SemaContext& ctx) {
    bool isOwned = false;
    for (std::string_view md : fs.modifiers)
        if (md == "owned") { isOwned = true; break; }
    if (!isOwned) return {};
    if (fs.posParam) return {};  // §9.1 / §22.10 positional field — see above
    if (auto* fd = dynamic_cast<const ast::FieldDecl*>(fs.decl)) {
        if (!fd->type || !fd->type->name || fd->type->name->parts.size() != 1)
            return {};
        return fd->type->name->parts.back();
    }
    const TypeRef* ft = ctx.importedMemberType(&fs);
    if (!ft || ft->kind != TypeRef::Kind::Named || ft->declaration) return {};
    std::string_view n = ft->importedName;
    // A qualified head (`Dep.Thing`) is not a type-parameter spelling; the local
    // branch rejects it via `parts.size() != 1` and this is the same rejection.
    if (n.empty() || n.find('.') != std::string_view::npos) return {};
    return n;
}

// Loud, UNCONDITIONAL failure (never compiled out by NDEBUG — matching
// src/common/AwaitScan.cpp's convention rather than a plain `assert()`,
// which release builds strip) for a `kNullDeclClassConstraints` table entry
// (§14.2/§14.4, fix #4305, send-back review) whose recorded slot has fallen
// out of range for its own name's `builtinTypeArity`. The table is
// hand-typed and nothing else pins its shape against the arity table it
// depends on: if a listed name's arity ever changes, the bounds check at
// the call site (`c.slot < ref.genericArgs.size()`) would otherwise
// silently stop firing for it — no crash, no failing test, just a quietly
// disarmed §14.2/§14.4 check. This makes that failure mode loud instead.
// fix #4679 / §4.14 / §14.4 / §28.9 (v0.307, last §4.14/§14.4 reject case
// from the issue's enumeration — `l4_14_0013` "OwningBuffer<string> is
// admitted"): the OwningBuffer/Span/ArraySpan family REJECTS the runtime-
// managed reference types as T (string, function types). Helper for the
// inline annotation-site check below — encapsulates the two-shape
// detection (Kind::Primitive + PrimitiveType::String for the `string`
// keyword, Kind::Function for the function type) so the rejection arm
// has one predicate rather than two inline tests that would have to be
// kept coherent. Returns false on a null ref, an Error ref, or any kind
// that is neither — caller should treat a false answer as "not rejected
// at this site; defer to other checks".
static bool isRuntimeManagedReferenceType(const TypeRef* el) {
    if (!el) return false;
    if (el->kind == TypeRef::Kind::Error) return false;
    // `string` is the §4.6 keyword-spelled, §28.9-runtime-managed primitive.
    if (el->kind == TypeRef::Kind::Primitive &&
        el->primitive == PrimitiveType::String) {
        return true;
    }
    // Function types (§27.1) — every spelling produces a Kind::Function
    // TypeRef — are the §28.9 second runtime-managed family.
    if (el->kind == TypeRef::Kind::Function) return true;
    return false;
}

[[noreturn]] static void unhandledNullDeclClassConstraintSlot(
    std::string_view name, std::size_t slot, int arity) {
    std::fprintf(stderr,
        "internal compiler error: src/sema/TypeResolution_Names.cpp's "
        "kNullDeclClassConstraints table names `%.*s` slot %zu, but "
        "Resolver::builtinTypeArity(\"%.*s\") now reports arity %d -- the "
        "table entry is stale relative to the arity table it depends on "
        "(see fix #4305)\n",
        static_cast<int>(name.size()), name.data(),
        static_cast<std::size_t>(slot),
        static_cast<int>(name.size()), name.data(), arity);
    std::abort();
}

int Resolver::builtinTypeArity(std::string_view n) {
    if (n == "Type" || n == "IDisposable" || n == "IAsyncDisposable" ||
        n == "Subscription" || n == "CancellationToken" ||
        // §6.1 / §30.8: CancellationTokenSource requires `import System.Threading`
        // per the spec, but the compiler does not yet enforce import-gating for
        // System.Threading (same stance as KeyNotFoundException / System.Collections.
        // Generic — see the comment near the KeyNotFoundException entry below).
        n == "CancellationTokenSource" ||
        // stdlib §6.10 (v0.175, #808): TaskScope — the structured-concurrency
        // nursery. Requires `import System.Threading` per the spec; import-
        // gating not yet enforced (same stance as CancellationTokenSource).
        n == "TaskScope" ||
        // §9.8 / issue #550: ISerializable / IDeserializable (stdlib §2.14).
        // Zero-arity interfaces; auto-imported with System (no explicit import
        // required). Resolved here so that `: ISerializable` / `: IDeserializable`
        // in record/enum base-type lists compile without "unresolved type" errors.
        n == "ISerializable" || n == "IDeserializable" ||
        // §2.14 / issue #550: ISerializer / IDeserializer — parameter types in
        // the synthesised / hand-written Serialize(s: ISerializer) /
        // Deserialize(d: IDeserializer) signatures (stdlib §2.14).
        n == "ISerializer" || n == "IDeserializer" ||
        // §18.5 / stdlib §2.18 (v0.172, #812/#1339): IFormattable — the opt-in
        // interface a user type implements to accept a string-interpolation
        // format spec (`ToString(format: string): string`). Zero-arity,
        // auto-imported; resolved here so `: IFormattable` compiles.
        n == "IFormattable" ||
        // §31.4 (v0.360, #8414): IFailure — the built-in failure marker.
        // Zero-arity, auto-imported (module System); a synthesized builtin
        // interface symbol (SemaContext::isSynthesizedBuiltinInterfaceName).
        n == "IFailure") {
        return 0;
    }
    // Slice S25 (§31.4): language-built-in exception types, all
    // nullary, available without import.
    if (n == "Exception" || n == "ArgumentException" ||
        n == "ArgumentNullException" ||
        // stdlib §2.5/§4.4 (v0.183, #1396).
        n == "ArgumentOutOfRangeException" ||
        n == "ArithmeticException" ||
        n == "OverflowException" || n == "DivideByZeroException" ||
        n == "InvalidOperationException" ||
        // §31.4 / issue #601: DisposedAccessException — raised by checked
        // disposal mode (§28.2) on member access of a disposed instance; it
        // is under InvalidOperationException in the hierarchy (§31.4).
        n == "DisposedAccessException" ||
        n == "NotImplementedException" ||
        n == "NullReferenceException" ||
        n == "IndexOutOfRangeException" ||
        // issue #388 / stdlib §4.8: KeyNotFoundException — raised by the
        // Dictionary<K,V> indexer getter for an absent key. It lives in
        // System.Collections.Generic, which §2.3 auto-imports (v0.289,
        // proposal 0122 L3, #3843) — so resolving it (and its sibling
        // collection types Array/Dictionary/…) without an explicit import is
        // correct by design, not an unenforced gate. It joins the resolvable
        // built-in exception set for consistency, enabling `catch
        // KeyNotFoundException`.
        n == "KeyNotFoundException" ||
        n == "MatchFailureException" ||
        n == "OperationCanceledException" ||
        n == "TypeInitializationException" ||
        n == "FormatException" || n == "StackOverflowException" ||
        // §9.8 / issue #550: thrown by synthesised Serialize/Deserialize on
        // malformed binary input.
        n == "SerializationException" ||
        // issue #976 / stdlib §6.1 / §7.5: System.Threading TimeoutException and
        // the System.IO exception family. Per the spec these live in
        // System.Threading / System.IO and require `import`, but the compiler
        // does not yet enforce import-gating for those namespaces (File/Directory/
        // Path resolve without import too) — the still-open spec-ahead-of-impl
        // gap tracked by #3807 (unlike KeyNotFoundException's
        // System.Collections.Generic above, which v0.289 ratified as
        // auto-imported per §2.3, #3843). So they join the resolvable built-in
        // exception set, enabling `catch var ex: IOException` and `throw new
        // IOException(...)`. Hierarchy is in builtinExceptionHierarchy() (codegen).
        n == "TimeoutException" || n == "IOException" ||
        n == "FileNotFoundException" || n == "DirectoryNotFoundException" ||
        n == "EndOfStreamException" || n == "PathTooLongException" ||
        // §22.16 (v0.203, #2053): ContractViolationException — raised by the
        // always-on requires prologue (and the checked-contracts ensures/
        // invariant evaluation) when a clause evaluates false. Registered in
        // the built-in exception hierarchy (kBuiltinExceptionHierarchy, slice
        // 3) deriving directly from Exception; resolvable here so a
        // `catch ContractViolationException` arm type-checks.
        n == "ContractViolationException" ||
        // §31.4 (v0.162): the ExceptionInfo record — the element type of
        // Exception.CauseChain. A zero-arity built-in value type with three
        // string fields (TypeName, Message, StackTrace); resolves without import
        // so `var info: ExceptionInfo := ex.CauseChain[0]` type-checks.
        n == "ExceptionInfo") {
        return 0;
    }
    if (n == "Task") return kBuiltinTaskLike;
    // §6.6 / issue #974: TaskCompletionSource (non-generic, arity 0) and
    // TaskCompletionSource<T> (arity 1) share the same base name. Use
    // kBuiltinTaskLike so both arities (0 and 1) are accepted. The
    // distinction between the two is resolved at method-call time via
    // the presence or absence of a generic argument.
    if (n == "TaskCompletionSource") return kBuiltinTaskLike;
    // §6.6 / issue #974: OwningTaskCompletionSource<T> — always arity 1.
    if (n == "OwningTaskCompletionSource") return 1;
    if (n == "Array" || n == "OwningArray" || n == "OwningTask" ||
        n == "IEnumerable" || n == "IEnumerator" ||
        // stdlib §5 (issue #4178): IOrderedEnumerable<T> — the OrderBy/
        // OrderByDescending result interface (`: IEnumerable<T>`, arity 1,
        // same shape as its sibling IGrouping<TKey,T> below). The type
        // already flows through sema/codegen as a real lazy-query result
        // (ExprTypecheck.cpp / LlvmBackend_Calls3.cpp's "lazy sentinel")
        // whenever it is INFERRED (`var sorted := xs.OrderBy(...)`), but was
        // missing from this table, so writing it explicitly — a return type,
        // parameter type, local annotation, or generic argument — failed
        // "unresolved type name `IOrderedEnumerable`" even though the type
        // is fully functional. No user TypeDecl; same declaration-less
        // Named-ref shape as IGrouping/DictionaryEntry/DrainedEntry.
        n == "IOrderedEnumerable" ||
        n == "IAsyncEnumerable" || n == "IAsyncEnumerator" ||
        n == "IOwningEnumerable" || n == "IOwningEnumerator" ||
        n == "IOwningAsyncEnumerable" || n == "IOwningAsyncEnumerator" ||
        n == "IReadOnlyCollection" || n == "IReadOnlyList" ||
        n == "ICollection" || n == "IList" ||
        n == "IOwningCollection" || n == "IOwningList" ||
        n == "IEvent" || n == "IAsyncEvent" ||
        // fix #1832 / stdlib §6.5 (v0.187): the cross-domain publication-
        // point pair (sibling of IEvent/IAsyncEvent + EventSource/AsyncEventSource
        // above). ISharedEvent<out T> is the public subscribe-only face,
        // SharedEventSource<T> is the producer-side sealed class. Both are
        // declaration-less Named refs at arity 1, same shape as the instance
        // pair — the runtime synchronization is a follow-up slice; this just
        // admits the names so sema no longer rejects `SharedEventSource<int>`
        // / `ISharedEvent<int>` as "unresolved type name".
        n == "ISharedEvent" || n == "SharedEventSource" ||
        // stdlib §6.5 / spec §2.3 (fix #1536): EventSource<T> / AsyncEventSource<T>
        // — the producer-side (in-declaring-class) face of an event member
        // (§24). Per §2.3, `IEvent<T>`/`IAsyncEvent<T>` are auto-imported (they
        // are the public type of every event member) but `EventSource<T>` /
        // `AsyncEventSource<T>` require `import System.Threading`, like
        // `CancellationTokenSource` / `Mutex` and the rest of that module.
        // Before this fix neither name was registered at all, so a helper
        // method whose parameter type names the in-class face (spec-legal per
        // §24) could not be written. Same import-gating stance as
        // CancellationTokenSource/TaskScope above: not yet enforced. Arity 1
        // (single payload-type parameter); declaration stays null (no user
        // TypeDecl) — same representation as Channel<T> below.
        n == "EventSource" || n == "AsyncEventSource" ||
        // §2.8 / §2.9: auto-imported generic interfaces (stdlib §2.8–§2.9).
        // Registered here so they resolve as base types and field/param types
        // (fix #576: "unresolved type name 'IComparable'").
        // §5 / #975: IEqualityComparer<T> — the user-implemented equality agent
        // (Equals(a,b):bool, GetHashCode(value):int); arity 1.
        n == "IComparable" || n == "IEquatable" || n == "IEqualityComparer" ||
        // stdlib §2.19 / §11.8 (v0.176, #807): the static-abstraction
        // interfaces (abstract-only static members; recurrence-constrained).
        // Auto-imported, arity 1; the synthesized declaration is attached by
        // ctx_.builtinInterfaceSym below.
        n == "INumber" || n == "ISteppable" || n == "IParsable" ||
        // §3 stdlib collection types (arity 1):
        n == "Stack" || n == "OwningStack" ||
        n == "Queue" || n == "OwningQueue" ||
        n == "Set" || n == "OwningSet" ||
        n == "LinkedList" || n == "OwningLinkedList" ||
        // stdlib §4.20 (arity 1, #8472): Counter<K> — resolved as a view of
        // `Dictionary<K, int>` (see `TypeRef::counterView`).
        n == "Counter" ||
        // stdlib §4.21 (arity 1): OwningSlotMap<T> — registered here so that
        // `new OwningSlotMap<T>()` and `OwningSlotMap<T>` as a type argument
        // resolve without an explicit import. spec #7878 states it declares no indexer.
        n == "OwningSlotMap" ||
        // §28.13 / stdlib §2.16: Shared<T> and Weak<T> (arity 1).
        n == "Shared" || n == "Weak" ||
        // §4.6: LinkedListNode<T> is the node handle returned by Add*/Find; it
        // carries a single generic element-type parameter and is resolved
        // without a user TypeDecl (same pattern as the collection types above).
        n == "LinkedListNode" ||
        // §4.14 / issue #550: OwningBuffer<T> (e.g. OwningBuffer<byte> returned
        // by BinarySerializer.ToBytes() per stdlib §2.15).
        n == "OwningBuffer" ||
        // fix #3249 (§4.19, v0.186): FrozenArray<T> — the deeply-immutable,
        // fixed-size, bz_array_t*-backed shared-read primitive. Arity 1; the
        // resolved TypeRef carries no user TypeDecl (the declaration-less Named
        // shape every other §4 collection type uses here). Element-type
        // restriction is the §3.6 structural check (T must be a sendable value
        // type or string; classes/records excluded — the FrozenArray.From
        // copying overload does not admit class trees, the recorded pressure
        // on the §4.19 prose's "frozen ownership trees are a designed future
        // extension").
        n == "FrozenArray" ||
        // §4.14-§4.15 / issue #959: the concrete span VALUE types — borrowing
        // spans over Array<T> (ArraySpan/ReadOnlyArraySpan, §4.15) and owning
        // spans over OwningBuffer<T> (Span/ReadOnlySpan, §4.14). Each carries a
        // single element-type parameter and resolves to a Named TypeRef with a
        // null declaration (no user TypeDecl); codegen lowers them to the shared
        // bz.arrayspan struct {ptr,i32,i32} (lowerTypeRef / isSpanLikeTypeName).
        // Registering them lets a span be used as a parameter type, local
        // annotation, or record field type — not just inferred from `.AsSpan()`.
        //
        // §4.16 / issue #970: IReadOnlySpan<T> is the read-only interface over
        // any span. Spans can be implicitly boxed into it for call-bounded
        // parameter use (§8.6 call-bounded boxing). The synthesized TypeSymbol is
        // produced by ctx_.builtinInterfaceSym("IReadOnlySpan") below.
        n == "ArraySpan" || n == "ReadOnlyArraySpan" ||
        n == "Span" || n == "ReadOnlySpan" ||
        n == "IReadOnlySpan") {
        return 1;
    }
    // §3 stdlib two-parameter collection types (arity 2):
    if (n == "Dictionary" || n == "OwningDictionary") return 2;
    // §4 stdlib sorted collection types (stdlib §4.12/§4.13, v0.165 / #1354):
    // SortedDictionary<K,V> (arity 2) and SortedSet<T> (arity 1).  Both conform
    // to IReadOnlyCollection per the §4 update; registering them lets
    // for-in / LINQ / member-call type-checking proceed without "unresolved type".
    if (n == "SortedDictionary") return 2;
    if (n == "SortedSet") return 1;
    // issue #2794 (stdlib §4.8 / §4.9 / §5): the three 2-parameter built-in
    // entry/grouping types the compiler knows but `builtinTypeArity`'s hand
    // list was missing. Each is in a documented public surface
    // (`DictionaryEntry<K,V>` record, §4.8; `DrainedEntry<K,V>` class, §4.9;
    // `IGrouping<TKey,T>` interface, §5) yet was unresolvable as a WRITTEN
    // type annotation — `unresolved type name`, no exception for arity or
    // member-call surface — which prevented any helper method whose
    // signature names one from compiling. The same shape as EventSource
    // (#1536) and the Channel<T> family: arity 2, no user TypeDecl,
    // declaration stays null, codegen lowers via the dedicated arm at
    // LlvmBackend_Layout.cpp:1353 (DictionaryEntry / DrainedEntry — {K,V}
    // struct) or the §4 heap-pointer builtin arm (IGrouping — ptrTy(),
    // already a member of `kHeapPointerReferenceBuiltins`).
    if (n == "DictionaryEntry" || n == "DrainedEntry" ||
        n == "IGrouping") return 2;
    // fix #4202 / spec §15.4.1 (v0.334): the collection-literal target protocol
    // interfaces. Arity 2; the synthesized declaration is attached by
    // ctx_.builtinInterfaceSym below. A class conforming to one of these
    // opts into sequence-literal construction (§15.4.1). These are static
    // interfaces (declare only static members) and contribute no itable slots.
    // declareVtables Pass D skips any interface with no non-static members,
    // so these do not affect class layout / itables.
    if (n == "ICollectionLiteralTarget" ||
        n == "IOwningCollectionLiteralTarget") return 2;
    // §30.14 / §30.15 (#600): Channel<T> and ChannelSender<T> (arity 1).
    // Domain is a static class (arity 0); ChannelClosedException is a nullary
    // exception type (§30.15); DomainFaultedException is a nullary exception.
    // §6.9 / §30.15 v0.174 (#809): ChannelFullException — nullary exception
    // raised by the sync Send on a full bounded channel.
    if (n == "Channel" || n == "ChannelSender") return 1;
    if (n == "Domain" || n == "ChannelClosedException" ||
        n == "ChannelFullException" ||
        n == "DomainFaultedException") return 0;
    // §6.4 / issue #647: Atomic<T> (arity 1) and AtomicInteger<T> (arity 1).
    // Both are generic compiler-intrinsic classes; T is restricted by the compiler
    // (see ExprTypecheck_Exprs.cpp).
    if (n == "Atomic" || n == "AtomicInteger") return 1;
    // §16.5 / issue #922: Range<T> is a compiler-intrinsic record (§9.8).
    // `var r: Range<int> := 1..5` is normative syntax (§16.5); arity 1 so
    // the explicit annotation resolves.  The resolved TypeRef receives
    // declaration = ctx_.builtinClassSym("Range") below (same pointer as the
    // inferred form) so isRangeType / .Start/.End / for-in codegen recognise
    // it identically to the inferred `1..5` form.
    if (n == "Range") return 1;
    // §10.5 / stdlib: `Ptr<T>` — compiler-intrinsic FFI pointer record (the
    // generic sibling of IntPtr/UIntPtr in stdlib §10). Arity 1; resolves to
    // a Named TypeRef with declaration = ctx_.builtinClassSym("Ptr") below,
    // same shape every other compiler-intrinsic arity-1 type uses here.
    // Without this registration `record ForeignBuf(P: Ptr<byte>)` errors
    // "unresolved type name `Ptr`" before isAdmissibleComponentType (#3327)
    // ever sees it, so the §9.2/§25.2 reject of FFI-pointer-component records
    // is unreachable.
    if (n == "Ptr") return 1;
    // issue #545: __Buffer<T> — fixed-capacity compiler-intrinsic primitive (arity 1).
    // T restricted to value-type primitives (int/byte/short/long/double/decimal/
    // char/bool) in this revision; class-element __Buffer is the §5.20 design pass.
    // fix #5390 (§2.3, v0.314): the builtin was previously named "Buffer". The
    // rename to "__Buffer" makes it internal-only (not always-available). "Buffer"
    // without a declaration in scope is now an unresolved type.
    if (n == "__Buffer") return 1;
    // §6.2 / issue #647: Mutex and Lock — synchronization primitives.
    // Mutex has a public constructor(). Lock has NO public constructor (obtained
    // only from Mutex.Acquire / TryAcquire); both are nullary class types.
    if (n == "Mutex" || n == "Lock") return 0;
    // §6.3 / issue #647: Semaphore and SemaphoreToken — counting semaphore.
    // Semaphore has constructor(initialCount: int) and constructor(initialCount,
    // maxCount); SemaphoreToken has NO public constructor (obtained only from
    // Semaphore.Acquire / TryAcquire); both are nullary class types here.
    if (n == "Semaphore" || n == "SemaphoreToken") return 0;
    // §3.3 / issue #883: ReadOnlyStringSpan — a string-backed read-only span
    // (System.Text, auto-imported). Non-generic record viewing a contiguous
    // range of a `string` (Source: string, Start: int, Length: int). Distinct
    // from ReadOnlySpan<char> (which views an OwningBuffer<char>) because string
    // storage is adaptive (1/2/4 bytes per code point — §4.6). Zero-arity.
    if (n == "ReadOnlyStringSpan") return 0;
    // §9.4 / issue #654: Boolean — builtin record aliased by `bool`; zero-arity.
    // Registered so `Boolean.TryParse(...)` resolves without "unresolved type".
    if (n == "Boolean") return 0;
    // §2.12 / issue #654: BitConverter — static class for IEEE 754
    // bit-reinterpretation; zero-arity, auto-imported.
    if (n == "BitConverter") return 0;
    // §3 nullary stdlib classes:
    if (n == "StringBuilder" || n == "Random" ||
        n == "DateTime" || n == "TimeSpan" ||
        // per §2.5 / #1357: DateOnly and TimeOnly — value types (stored as i32),
        // auto-imported like DateTime/TimeSpan; no user TypeDecl.
        n == "DateOnly" || n == "TimeOnly" ||
        // stdlib §2.6 (#1464): Guid — a 128-bit value record ({i64,i64}),
        // auto-imported like the temporal value types; no user TypeDecl. Without
        // this, `g: Guid` / `: Guid` / field-of-Guid annotations errored
        // "unresolved type name `Guid`" even though `Guid.NewGuid()` etc. work.
        n == "Guid" ||
        n == "File" || n == "Directory" || n == "Path" ||
        // stdlib §7.2 / issue #645: FileStream — the concrete §7.1 Stream over
        // an OS file handle. A heap-allocated builtin class (bz_filestream_t*)
        // with no user TypeDecl, disposable per §7.2's flush-on-dispose
        // contract. Its FileMode/FileAccess/SeekOrigin enums are NOT here —
        // they are ordinary Bezel enums injected by the stdlib prelude
        // (Driver.cpp), so they carry real TypeDecls.
        n == "FileStream" ||
        // fix #4867 / stdlib §7.1: Stream — abstract base for byte I/O.
        n == "Stream" ||
        // fix #4867 / stdlib §7.4: TextReader / TextWriter — abstract bases for
        // character input / output.
        n == "TextReader" || n == "TextWriter" ||
        n == "Encoding" || n == "Linq" ||
        // §2.15 / issue #550: BinarySerializer / BinaryDeserializer (opaque
        // runtime handles; require `import System.Serialization` per spec, but
        // like CancellationTokenSource we do not yet enforce import-gating here).
        n == "BinarySerializer" || n == "BinaryDeserializer" ||
        // §2.15 / issue #550: JsonSerializer / JsonDeserializer (opaque
        // runtime handles; same import-gating behaviour as Binary variants).
        n == "JsonSerializer" || n == "JsonDeserializer" ||
        // §2.15 / issue #687: JsonOptions — a compiler-known value record
        // (Indented: bool, IndentWidth: int, AllowTrailingCommas: bool,
        // IgnoreUnknownFields: bool, MaxDepth: int). Requires
        // `import System.Serialization` like the serializer/deserializer types.
        n == "JsonOptions" ||
        // §8.1 / issue #646: Stopwatch — heap-allocated timing class.
        // §8.2 / issue #646: Debug — static class for assertions and logging.
        // Both require `import System.Diagnostics` per spec (stdlib §8); the
        // gate enforcing that import lives below at the §2.3 admission site,
        // mirroring #631's System.Serialization pattern. The admission here
        // makes the type name resolvable to a Named ref with a null
        // declaration; the import gate fires only when the required import
        // is absent (and emits a diagnostic so codegen does not silently run).
        n == "Stopwatch" || n == "Debug") return 0;
    // §32.5 / stdlib §10: FFI-boundary types. IntPtr/UIntPtr are
    // compiler-intrinsic value types (pointer-sized integers); CString,
    // WString, RawBytes are FFI-boundary classes. They have no user
    // TypeDecl, so — like the §3 built-ins above — they resolve to a
    // Named TypeRef with a null declaration. All are nullary. Making them
    // resolvable lets §32 extern signatures using them compile (§32.5);
    // before this they errored "unresolved type name".
    if (n == "IntPtr" || n == "UIntPtr" ||
        n == "CString" || n == "WString" || n == "RawBytes") return 0;
    return kNotBuiltin;
}

// §26.4/§26.5 (#1599): recursively walk `target`'s generic-argument list,
// binding each bare single-segment non-nullable identifier as a block-level
// type parameter of the enclosing extension — at any nesting depth (v0.183:
// "The binding rule applies at any nesting depth of the extended type's
// argument positions... `extension IEnumerable<Array<T>>` binds T").
//
// A generic arg that is a `Named` type carrying its own non-empty
// `genericArgs` (e.g. `Array<byte>` or `Array<T>`) is itself a generic
// instantiation — per §26.4 "a concrete instantiation is written with...
// generic instantiations (`extension IEnumerable<int>`, `extension
// IEnumerable<Array<byte>>`)". Its head name (`Array`) is therefore NEVER a
// free type parameter, even though the name is a bare single segment and
// non-nullable — only recurse into ITS generic args to find any nested bare
// identifiers to bind. This is the #1599 fix: previously the single,
// non-recursive top-level loop treated any bare single-segment name as a
// type-parameter head regardless of whether it carried its own generic args,
// so `Array<byte>`'s own head `Array` was wrongly bound as a fresh free type
// parameter (silently discarding the `<byte>` argument) and the extension
// target unified with any `IEnumerable<X>` receiver.
//
// `functionSlotDiagReported` is shared with the recursive calls so the §26.4
// diagnostic fires EXACTLY ONCE per extension head (per issue #4448,
// v0.303, the spec's "should report once per extension head, at the
// offending identifier" wording) — even when the function-type slot is
// nested under multiple generic-instantiation heads
// (`extension IEnumerable<Array<(T) -> T>>`).
void Resolver::bindExtensionTargetTypeParams(
        const ast::Type& target, Scope& extScope, Scope* parent,
        bool& functionSlotDiagReported) {
    for (const auto& ga : target.genericArgs) {
        if (!ga) continue;
        if (ga->kind == ast::TypeKind::Named && ga->name &&
            ga->name->parts.size() == 1 && !ga->genericArgs.empty()) {
            // Concrete generic-instantiation head (e.g. `Array` in
            // `Array<byte>` / `Array<T>`): not a free type parameter.
            // Recurse to bind any nested bare identifiers in its own args.
            bindExtensionTargetTypeParams(*ga, extScope, parent,
                                          functionSlotDiagReported);
            continue;
        }
        if (ga->kind == ast::TypeKind::Named &&
            ga->name && ga->name->parts.size() == 1 &&
            ga->nullable) {
            // §26.4 (v0.183): "A nullable-marked identifier in an
            // argument position (`extension Array<T?>`) binds
            // nothing and is a compile error naming this rule —
            // only the bare non-nullable identifier introduces a
            // parameter." Report THIS specific rule here, at the
            // declaration, rather than falling through to ordinary
            // name resolution on `T` below: (1) the generic
            // "unresolved type name" fallback is actively
            // misleading here — `T` is not a typo, it is written
            // in exactly the position a type-parameter head would
            // occupy, just illegally nullable-marked; and (2) if an
            // unrelated type happened to be named `T` in enclosing
            // scope, ordinary name resolution would silently bind
            // to it instead of erroring — precisely the
            // action-at-a-distance hazard this rule exists to rule
            // out (mirroring the non-nullable binding rule's
            // "always, shadowing any same-named type in scope").
            std::string_view paramName = ga->name->parts[0];
            ctx_.diagnostics().report(
                Severity::Error, ga->span.begin,
                "nullable-marked type-parameter head `" +
                std::string(paramName) +
                "?` is not permitted in an extension's target type "
                "(§26.4): only a bare, non-nullable identifier "
                "introduces a block-level type parameter — write `" +
                std::string(paramName) + "` (a bare `" +
                std::string(paramName) + "` already unifies with a "
                "nullable receiver argument, e.g. `Array<int?>`)");
            // Register the (unbound) name anyway so the recursive
            // resolution of this same argument just below does not
            // cascade a second, redundant "unresolved type name"
            // diagnostic over the identical span — the rule above
            // is the diagnostic of record for this declaration.
            extScope.names[paramName] = nullptr;
            continue;
        }
        if (ga->kind == ast::TypeKind::Named &&
            ga->name && ga->name->parts.size() == 1 &&
            !ga->nullable) {
            // Single-part bare name with no generic args of its own: treat
            // as a type parameter.
            std::string_view paramName = ga->name->parts[0];
            // §14.1 / §26.4 (fix #5393, v0.314): the names in one type-parameter
            // list are distinct.  Check for duplicate within this list first.
            if (extScope.names.count(paramName) > 0) {
                ctx_.diagnostics().report(
                    Severity::Error, ga->span.begin,
                    "duplicate type parameter name `" +
                        std::string(paramName) +
                        "` in this type-parameter list (§14.1, v0.314)");
            }
            // §26.4 (#1346, v0.160): warn when the bare identifier that
            // becomes a block-level type parameter shadows a same-named
            // type already in scope. The binding is always the extension's
            // type parameter (action-at-a-distance would silently re-mean
            // the block if we fell back to the scope-found type), but a
            // shadowing author may not have intended the override.
            for (Scope* s = parent; s; s = s->parent) {
                auto it = s->names.find(paramName);
                if (it != s->names.end()) {
                    if (it->second != nullptr) {
                        ctx_.diagnostics().report(
                            Severity::Warning, ga->span.begin,
                            "type parameter `" + std::string(paramName) +
                            "` in this extension block shadows the type `" +
                            std::string(it->second->name) +
                            "` that is in scope (§26.4); the extension "
                            "type parameter always takes precedence");
                    }
                    break;
                }
            }
            extScope.names[paramName] = nullptr;
            continue;
        }
        if (ga->kind == ast::TypeKind::Function) {
            // §26.4 (v0.303, issue #4448): "Argument positions" are a
            // constructed generic type's argument positions and nothing
            // else — a function type's parameter and return slots are
            // NOT among them, so `extension Array<(T) -> T>` binds no
            // `T`, and the bare identifier there is a compile error
            // naming this rule rather than an unresolved-name error.
            // The nesting clause composes only through generic
            // arguments — `extension IEnumerable<Array<(T) -> T>>`
            // binds nothing either. This is the same near-miss, same
            // treatment as the nullable-marked argument-position
            // diagnostic above (which is itself §26.4's other named
            // reject): do NOT fall through to the generic "unresolved
            // type name `T`" fallback, because that is actively
            // misleading here — `T` is not a typo, it is written in
            // exactly the position a type-parameter head would occupy
            // (had the surrounding slot been an argument position
            // rather than a function-type slot). Report THIS rule
            // here, at the first offending bare identifier inside the
            // function type, naming the section and the reason.
            auto tryBare = [&](const ast::Type* t) -> std::string_view {
                if (t && t->kind == ast::TypeKind::Named &&
                    t->name && t->name->parts.size() == 1 &&
                    !t->nullable) {
                    std::string_view n = t->name->parts[0];
                    // The §26.4 diagnostic REPLACES the generic "unresolved
                    // type name" fallback (per issue #4448: "a compile
                    // error naming this rule rather than an unresolved-
                    // name error"). Skip any bare identifier that would
                    // resolve normally — i.e. primitives, built-in types
                    // (Array / String / Exception / ...), and types
                    // already in scope via the enclosing module —
                    // because for those `resolveNamed` does NOT emit
                    // "unresolved type name" and there is nothing to
                    // replace. The bare form matters precisely because
                    // it would otherwise cascade two `unresolved type
                    // name `T`` errors for one mistake (#4192's repro);
                    // a resolvable identifier is not that mistake.
                    if (primitiveFromName(n) != PrimitiveType::None)
                        return {};
                    if (isBuiltinTypeName(n))
                        return {};
                    if (lookupName(n, parent) != nullptr)
                        return {};
                    return n;
                }
                return {};
            };
            std::string_view firstBare;
            SourceLocation firstBareLoc = ga->span.begin;
            for (const auto& p : ga->funcParams) {
                auto n = tryBare(p.type.get());
                if (!n.empty()) {
                    // Register the unbound name anyway so the recursive
                    // resolution of this same argument below does not
                    // cascade a second, redundant "unresolved type
                    // name" diagnostic over the identical span — this
                    // rule is the diagnostic of record for the
                    // declaration, exactly as the nullable-marked arm
                    // above does. The same suppression is required for
                    // any *other* bare identifiers that appear in the
                    // same function type: each would otherwise fall
                    // through to ordinary name resolution and trigger
                    // an "unresolved type name" error of its own.
                    extScope.names[n] = nullptr;
                    if (firstBare.empty()) {
                        firstBare = n;
                        firstBareLoc = p.type->span.begin;
                    }
                }
            }
            if (ga->funcReturn) {
                auto n = tryBare(ga->funcReturn.get());
                if (!n.empty()) {
                    extScope.names[n] = nullptr;
                    if (firstBare.empty()) {
                        firstBare = n;
                        firstBareLoc = ga->funcReturn->span.begin;
                    }
                }
            }
            if (!firstBare.empty() && !functionSlotDiagReported) {
                ctx_.diagnostics().report(
                    Severity::Error, firstBareLoc,
                    "bare identifier `" + std::string(firstBare) +
                    "` in an extension's target-type function slot binds "
                    "nothing (§26.4): a function type's parameter and "
                    "return slots are not argument positions \xE2\x80\x94 "
                    "binding reaches only a constructed generic type's "
                    "argument positions, at any nesting depth through "
                    "generic arguments");
                functionSlotDiagReported = true;
            }
        }
    }
}

// fix #4144 (§26.2, v0.295): the extendable-target list is CLOSED — the
// section states exactly which kinds may be extended (classes including
// `Object`, interfaces, records, enums, built-in primitives) and exactly
// which may not (type parameters, nullable types directly, function types,
// choices, inline-array types) — but nothing in `src/sema/` gated
// `ExtensionDecl`'s resolved target kind against that list. A `choice`
// target reached codegen and crashed with an unterminated basic block
// (`case this of` lowering has no extension-aware branch, #4144); a nullable
// target (`extension int?`) reaches a DIFFERENT codegen crash (a
// call-parameter-type IR-verifier failure), because
// `extensionTargetMatchesReceiver` (ExprTypecheck.cpp ~6150) explicitly
// documents "ignoring nullability... because §26.2 forbids `extension
// int?`" — an invariant nothing was enforcing; a function-type target
// silently compiles and runs with the extension member's body degraded to
// a no-op via the #3079 backstop. Inline-array targets are the one kind
// that does NOT reach a crash today — an unrelated, pre-existing blanket
// member-lookup gate (ExprTypecheck_Calls.cpp ~15859) already rejects any
// non-allow-listed member access on an inline-array RECEIVER, citing
// §26.2 — but the extension DECLARATION itself still compiles clean with
// dead, uncallable members, which is not what a closed list means. Reject
// all four live-crash/live-gap kinds here, at the declaration site, right
// after the target type resolves — before any member of the block is
// typechecked or reaches codegen.
//
// "Type parameters" (`extension T` is meaningless, §26.2) is the fifth
// listed kind and is deliberately NOT given a case here: an extension's
// own §26.4 type-parameter binding only auto-binds a bare identifier
// found in the target type's GENERIC ARGUMENT positions
// (`bindExtensionTargetTypeParams` above), never the target type's own
// head, so a bare `extension T` can only ever resolve `T` as an ordinary
// name lookup — succeeding only if `T` names a real declared type (in
// which case it extends that concrete type, which is legitimate and not
// an instance of this rule at all) or failing with the existing, general
// "unresolved type name" diagnostic. There is no TypeRef shape a live
// program can produce here that represents "the target IS a type
// parameter", so there is nothing this gate could observe and reject that
// current behavior does not already handle correctly.
void Resolver::rejectDisallowedExtensionTarget(const ast::ExtensionDecl& ext) {
    if (!ext.targetType) return;
    const TypeRef* ref = ctx_.resolvedType(*ext.targetType);
    if (!ref) return;
    const SourceLocation loc = ext.targetType->span.begin;
    // §26.2: "Nullable types directly (`extension int?`). Extend the
    // non-nullable form; callers handle nullability at the call site with
    // `?.` (§7.5)." — the TOP-LEVEL nullable marker on the target type
    // itself; a nullable type nested inside a generic argument position
    // (`extension Array<int?>`) is unaffected — §26.4 already covers that
    // a bare block-level parameter unifies with nullable arguments.
    if (ref->nullable) {
        ctx_.diagnostics().report(
            Severity::Error, loc,
            "cannot extend a nullable type directly (\xC2\xA7""26.2): "
            "extend the non-nullable form instead \xE2\x80\x94 callers "
            "handle nullability at the call site with `?.` "
            "(\xC2\xA7""7.5)");
        return;
    }
    switch (ref->kind) {
        case TypeRef::Kind::Named: {
            // §26.2: "Choices. The extendable list above is closed against
            // the choice kind..."
            if (ref->declaration &&
                ref->declaration->kind == ast::TypeDeclKind::Choice) {
                ctx_.diagnostics().report(
                    Severity::Error, loc,
                    "cannot extend a choice type `" +
                    std::string(ref->declaration->name) +
                    "` (\xC2\xA7""26.2): the extendable list is closed "
                    "against the choice kind \xE2\x80\x94 no \xC2\xA7""14.2 "
                    "constraint names the value-like classification bound a "
                    "payload-generic extension surface would need, and "
                    "stdlib `Result<T, E>`'s value-payload combinator "
                    "surface is compiler-provided (\xC2\xA7""35.2), not an "
                    "extension block");
            }
            return;
        }
        case TypeRef::Kind::Function:
            // §26.2: "Function types."
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "cannot extend a function type (\xC2\xA7""26.2)");
            return;
        case TypeRef::Kind::InlineArray:
            // §26.2: "Inline-array types (`extension [N]T`). Inline arrays
            // are value-typed but their identity is per-size... so an
            // extension declaration would have to fix N, making the form
            // rarely useful."
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "cannot extend an inline-array type (\xC2\xA7""26.2): inline "
                "arrays are value-typed but their identity is per-size "
                "(`[3]int` and `[4]int` are distinct types), so an "
                "extension declaration would have to fix N \xE2\x80\x94 "
                "write a static method that takes a specific inline-array "
                "type per overload, or a heap-array view (`Array<T>`) the "
                "caller constructs from the inline array's contents");
            return;
        default:
            return;
    }
}

// fix #5549 (§26.4, §14.2 v0.338): a bare non-nullable argument of a generic
// extension head is a block-level type parameter, and the extended type's
// declared constraint on that position is decided by the BLOCK's `where`
// clause and nothing else (§14.2 *A type parameter as the type argument*,
// case 1). The instantiation-site check cannot decide it: the argument is a
// generic-parameter marker, so checkGenericConstraints defers it to
// recordDeferredNested, which records nothing outside a type body. This pass
// checks each such position directly.
//
// Requirement kinds (§14.2 case 1 and *Interface conformance* rule 6):
//  - `class` is guaranteed by `class`, by a bound naming a class, and by a
//    bound naming IDisposable or an interface extending it (line 2391); an
//    ordinary interface bound does not guarantee it (its conforming set is
//    open).
//  - `notnull` is implied by any type bound (§14.2 *Type-bound* paragraph).
//  - `new()` and `value` are guaranteed only by the same item.
//  - `hashable` / `sendable` (derived-property constraints) only by the same
//    item.
//  - `where U: I` (a type bound) is guaranteed by a block bound that names I
//    or an interface extending I (rule 6); a named class requirement by a
//    bound naming that class or one derived from it.
// Where a bound's declaration is imported or unresolved, the requirement is
// ADMITTED (undecided), not guessed; that residual is named in the commit.
namespace {

// The single-segment name of a bound node, ignoring generic arguments and
// nullability, or empty.
std::string_view boundNameOfAst(const ast::Type* t) {
    if (!t || !t->name || t->name->parts.size() != 1) return {};
    return t->name->parts.front();
}

// The name of a `type` constraint's bound, from the declaring node or from
// the imported artifact's TypeRef.
std::string_view boundNameOfConstraint(const GenericParamConstraint& c) {
    if (c.astBound) return boundNameOfAst(c.astBound);
    const TypeRef* b = c.importedBound;
    if (!b) return {};
    if (b->declaration) return b->declaration->name;
    std::string_view n = b->importedName;
    std::size_t dot = n.rfind('.');
    return dot == std::string_view::npos ? n : n.substr(dot + 1);
}

// Three-valued answer of a conformance / derivation walk.
enum class Tri { Yes, No, Unknown };

} // namespace

// fix #5998 item 4 (§14.2 "A type parameter as the type argument", case 1,
// v0.355): does the type parameter `name` in the current declaration context
// CARRY the constraint `kind`?
//
// §14.2 case 1: "The argument is a type parameter `P` ... the constraint is
// decided at that site, by `P`'s own constraints. ... A derived-property
// constraint is guaranteed only by `P`'s carrying the same constraint, since
// nothing is inferred." The parameter's own constraints are its declaration's
// `where` clause — the extension block's for a block parameter (§26.4: the
// block's parameters are constrained by its `where` clause and nothing else),
// the enclosing type's for a type parameter, the method's for a method
// parameter.
//
// The three clause sets are consulted in UNION — the same shape
// `checkOwnedDeclType`'s `hasValueConstraint` uses: a name is bound by
// whichever declaration declares it, and a shadowing name is a separate
// binding the union cannot tell apart (the NARROW, under-rejecting direction
// this codebase prefers for such a consultation).
bool Resolver::paramCarriesConstraint(std::string_view name,
                                       std::string_view kind) const {
    auto scan = [&](const std::vector<ast::GenericConstraint>& gcs) -> bool {
        for (const auto& gc : gcs) {
            if (gc.typeParam != name) continue;
            for (const auto& item : gc.items)
                if (item.kind == kind) return true;
        }
        return false;
    };
    if (currentExtensionConstraints_ && scan(*currentExtensionConstraints_))
        return true;
    if (currentMethodConstraints_ && scan(*currentMethodConstraints_))
        return true;
    if (currentOuterType_) {
        // fix #5998 / the imported-symbol ratchet (§14.2, v0.355): the
        // ENCLOSING TYPE's own `where` clause is read off the TypeSymbol's
        // generic-parameter SYMBOLS — the channel #3146 (family F13 of
        // umbrella #3152) put the §14.2 constraints on — and NOT through
        // `Symbol::decl` into the declaring `ast::TypeDecl`.
        //
        // The AST-gated read is exactly the class-1 seam the imported-symbol
        // ratchet counts (`scripts/check_imported_symbol_reads.py`): `Symbol::
        // decl` is null for an IMPORTED symbol, so the `dynamic_cast` into
        // `ast::TypeDecl` answered "this type carries no `sendable`
        // constraint" — silently, and wrongly: §14.2 case 1 decides the
        // constraint at the site by the PARAMETER's own constraints, and the
        // parameter's constraints are carried on the symbol on BOTH sides of
        // a module boundary.
        //
        // The two sources agree for a LOCAL type: `SymbolCollection::
        // collectGenericParams` re-keys the declaring node's `where` clauses
        // onto the parameter symbols, so `GenericParamSymbol::constraints`
        // holds exactly the items the AST scan saw — the historical
        // `where T is owned` modifier form carries no items and is dropped by
        // both. So this is a NARROWING of where the fact is read, not a
        // change of what it answers.
        //
        // The `// SEAM-ACCESSOR:` marker that used to sit on this read (the
        // `dynamic_cast<const ast::TypeDecl*>(currentOuterType_->decl)` that
        // b420357f marked) is GONE with the read: the marker exempts a read
        // from the ratchet's count, and there is no read left to exempt. The
        // fact now comes off the SYMBOL, which carries it on both sides of a
        // module boundary.
        for (const Symbol* gp : currentOuterType_->genericParams) {
            const auto* gps = dynamic_cast<const GenericParamSymbol*>(gp);
            if (!gps || gps->name != name) continue;
            for (const auto& c : gps->constraints)
                if (c.kind == kind) return true;
        }
    }
    return false;
}

void Resolver::checkExtensionHeadConstraints(const ast::ExtensionDecl& ext,
                                             Scope* scope) {
    if (!ext.targetType) return;
    const TypeRef* head = ctx_.resolvedType(*ext.targetType);
    if (!head || head->kind != TypeRef::Kind::Named) return;
    const auto& argAsts = ext.targetType->genericArgs;

    // The block-level parameter named by head argument `i`, or empty when
    // that argument is not a bare non-nullable block parameter (a concrete
    // argument, a nullable `T?` which is rejected elsewhere, or a nested one).
    auto blockParamAt = [&](std::size_t i) -> std::string_view {
        const ast::Type* a = argAsts[i].get();
        if (!a || !isGenericParamRef(*a, scope)) return {};
        if (a->nullable || !a->genericArgs.empty()) return {};
        return a->name->parts.front();
    };

    // The block's own `where` clause items for parameter `p`.
    auto clauseOf = [&](std::string_view p) {
        std::vector<const ast::ConstraintItem*> items;
        for (const auto& gc : ext.genericConstraints) {
            if (gc.typeParam != p) continue;
            for (const auto& item : gc.items) items.push_back(&item);
        }
        return items;
    };

    // A module-local type declaration named `n`, or null (imported,
    // builtin, or unknown).
    auto moduleType = [&](std::string_view n) -> TypeSymbol* {
        if (n.empty() || !ctx_.module()) return nullptr;
        for (Symbol* c : ctx_.module()->children)
            if (c && c->name == n)
                if (auto* ts = dynamic_cast<TypeSymbol*>(c)) return ts;
        return nullptr;
    };
    // Does the type `t` have `target` among its base types, directly or
    // through its bases? Yes when found; No when every base resolves to a
    // symbol that does not lead to it; Unknown otherwise. A base without a
    // declaration (imported, builtin, or unresolved) is Unknown, never No.
    // Reads the sema base list (baseTypes), not the AST.
    std::function<Tri(const TypeSymbol&, std::string_view, int)> walk =
        [&](const TypeSymbol& t, std::string_view target, int depth) -> Tri {
        if (depth > 32) return Tri::Unknown;
        for (const TypeSymbol* b : t.baseTypes)
            if (b && b->name == target) return Tri::Yes;
        bool unknown = !t.nonSymbolBaseRefs.empty();
        for (const TypeSymbol* b : t.baseTypes) {
            if (!b || !b->decl) { unknown = true; continue; }
            Tri r = walk(*b, target, depth + 1);
            if (r == Tri::Yes) return Tri::Yes;
            if (r == Tri::Unknown) unknown = true;
        }
        return unknown ? Tri::Unknown : Tri::No;
    };

    // Is the block clause `items` a guarantee of `class` (§14.2 line 2391)?
    // Undecided (an unresolved or imported type bound) is reported true, i.e.
    // admitted.
    auto classGuaranteed = [&](const std::vector<const ast::ConstraintItem*>& items) {
        bool undecided = false;
        for (const ast::ConstraintItem* item : items) {
            if (item->kind == "class") return true;
            if (item->kind != "type") continue;
            std::string_view n = boundNameOfAst(item->typeArg.get());
            if (n == "IDisposable") return true;  // §14.2 line 2391
            TypeSymbol* bs = moduleType(n);
            if (!bs || !bs->decl) { undecided = true; continue; }
            if (bs->kind == ast::TypeDeclKind::Class) return true;
            if (bs->kind == ast::TypeDeclKind::Interface) {
                Tri t = walk(*bs, "IDisposable", 0);
                if (t == Tri::Yes) return true;
                if (t == Tri::Unknown) undecided = true;
            }
        }
        return undecided;
    };

    // A builtin owning collection carries no GenericParamSymbol constraints;
    // its stated `class` requirement on the owning slot is the table below
    // (stdlib owning collections). A builtin not listed there is not checked
    // (residual).
    struct BuiltinRequirement {
        std::string_view name;
        std::size_t slot;
        std::string_view constraint;
    };
    // Every BUILTIN head that DECLARES a `where` clause in the standard
    // library, with the SLOT that clause constrains and the constraint it
    // states. §26.4: "the extended type's declared constraints are decided
    // there as at an instantiation site (§14.2 *A type parameter as the type
    // argument*), by the parameters' constraints, which are the block's
    // `where` clause and nothing else" — so a head over one of these builtins
    // must restate the clause, exactly as the owning family already had to.
    //
    // The slots are the stdlib's own parameter positions, read from the
    // declarations themselves:
    //   stdlib §2.16  `Shared<T>` / `Weak<T>`              → `where T: class`
    //   stdlib §4.2   `IOwningCollection<T>` /
    //                `IOwningList<T>`                      → `where T: class`
    //   stdlib §4.5   `OwningArray<T>`                      → `where T: class`
    //   stdlib §4.7   `OwningLinkedList<T>`                 → `where T: class`
    //   stdlib §4.9   `OwningDictionary<K, V>` /
    //                `DrainedEntry<K, V>`                  → `where V: class`
    //   stdlib §4.10  `OwningSet<T>`                        → `where T: class`
    //   stdlib §4.11  `OwningStack<T>` / `OwningQueue<T>`   → `where T: class`
    //   stdlib §4.13  `IOwningEnumerable<T>` /
    //                `IOwningEnumerator<T>` /
    //                `IOwningAsyncEnumerable<T>` /
    //                `IOwningAsyncEnumerator<T>`           → `where T: class`
    //   stdlib §6.6   `OwningTaskCompletionSource<T>`       → `where T: class`
    //
    // The hash-keyed builtins (`Dictionary<K, V>`, `Set<T>`) are NOT in this
    // table, and neither are `SortedDictionary<K, V>` / `SortedSet<T>`: those
    // declarations state NO `where` clause (stdlib §4.8, §4.10, §4.17,
    // §4.18), so §26.4 has no declared constraint to restate there — the
    // hashable key rule is the type-level §3.6 rule 2 check at the
    // instantiation site, carried to the naming declaration's instantiations
    // (stdlib §4.20's recorded ruling), not a head constraint.
    static constexpr BuiltinRequirement kBuiltinHeadRequirements[] = {
        {"OwningArray", 0, "class"},      {"OwningSet", 0, "class"},
        {"OwningStack", 0, "class"},      {"OwningQueue", 0, "class"},
        {"OwningLinkedList", 0, "class"}, {"OwningDictionary", 1, "class"},
        {"Shared", 0, "class"},           {"Weak", 0, "class"},
        {"IOwningCollection", 0, "class"}, {"IOwningList", 0, "class"},
        {"IOwningEnumerable", 0, "class"}, {"IOwningEnumerator", 0, "class"},
        {"IOwningAsyncEnumerable", 0, "class"},
        {"IOwningAsyncEnumerator", 0, "class"},
        {"DrainedEntry", 1, "class"},
        {"OwningTaskCompletionSource", 0, "class"},
        // #8472 (v0.360): unlike the hash-keyed maps above, the declaration
        // `Counter<K> ... where K: hashable` (stdlib §4.20) DOES state a
        // clause, and spec §26.4 names it: "`extension Counter<K>` likewise
        // states `where K: hashable`". Matched only on the builtin Counter
        // view (a user `Counter` is not this declaration).
        {"Counter", 0, "hashable"},
    };

    if (!head->declaration || head->declaration->genericParams.empty()) {
        if (!ext.targetType->name || ext.targetType->name->parts.empty())
            return;
        const std::string_view headName = ext.targetType->name->parts.back();
        for (const BuiltinRequirement& req : kBuiltinHeadRequirements) {
            if (headName != req.name || req.slot >= argAsts.size()) continue;
            if (req.name == "Counter" && !head->counterView) continue;
            std::string_view param = blockParamAt(req.slot);
            if (param.empty()) continue;
            const auto items = clauseOf(param);
            bool ok = false;
            if (req.constraint == "class") {
                ok = classGuaranteed(items);
            } else {
                for (const ast::ConstraintItem* item : items)
                    if (item->kind == req.constraint) ok = true;
            }
            if (ok) continue;
            ctx_.diagnostics().report(
                Severity::Error, ext.targetType->span.begin,
                "type argument `" + std::string(param) +
                "` does not satisfy the constraint `where " +
                std::string(param) + ": " + std::string(req.constraint) +
                "` (\xC2\xA7""14.2): the builtin `" + std::string(headName) +
                "` requires its parameter to be " +
                (req.constraint == "class" ? "a class"
                                           : std::string(req.constraint)) +
                ", and an extension block's `where` clause must state it, "
                "since a block parameter inherits no constraint from the "
                "extended type (\xC2\xA7""26.4)");
        }
        return;
    }
    const TypeSymbol& tsym = *head->declaration;
    if (argAsts.size() != tsym.genericParams.size()) return;

    for (std::size_t i = 0; i < tsym.genericParams.size(); ++i) {
        auto* gp = dynamic_cast<GenericParamSymbol*>(tsym.genericParams[i]);
        if (!gp) continue;
        const std::string_view param = blockParamAt(i);
        if (param.empty()) continue;
        const auto items = clauseOf(param);
        for (const GenericParamConstraint& c : gp->constraints) {
            bool ok = true;
            std::string spelled;
            if (c.kind == "type") {
                std::string_view want = boundNameOfConstraint(c);
                // A bound naming another parameter of the extended type is
                // read at that position's block parameter (`where T: U` over
                // `Rel<A, B>` needs `where A: B`). Such a requirement is
                // guaranteed only by the identical bound name.
                bool viaParam = false;
                for (std::size_t k = 0; k < tsym.genericParams.size(); ++k) {
                    if (tsym.genericParams[k] &&
                        tsym.genericParams[k]->name == want) {
                        want = blockParamAt(k);
                        viaParam = true;
                        break;
                    }
                }
                if (want.empty()) continue;  // not a bare block parameter
                spelled = std::string(want);
                // A local interface or class requirement is decided by its
                // kind; an imported or unknown one is admitted.
                TypeSymbol* reqSym = viaParam ? nullptr : moduleType(want);
                if (!viaParam && !reqSym) continue;
                const bool reqIface =
                    reqSym && reqSym->kind == ast::TypeDeclKind::Interface;
                const bool reqClass =
                    reqSym && reqSym->kind == ast::TypeDeclKind::Class;
                if (!viaParam && !reqIface && !reqClass) continue;
                bool undecided = false;
                ok = false;
                for (const ast::ConstraintItem* item : items) {
                    if (item->kind != "type") continue;
                    std::string_view n = boundNameOfAst(item->typeArg.get());
                    if (n == want) { ok = true; break; }
                    // A different bound on a block-parameter requirement:
                    // not decided here, admitted (named in the commit).
                    if (viaParam) { undecided = true; continue; }
                    TypeSymbol* bs = moduleType(n);
                    if (!bs || !bs->decl) { undecided = true; continue; }
                    if (reqIface) {
                        // Rule 6 (L2428): a bound naming I or an interface
                        // extending I. A class bound conforms to the
                        // interfaces in its own base list (rule 1), so a
                        // class whose base chain reaches I satisfies I at
                        // every substitution (L2391: "exactly when its
                        // constraints guarantee it at every substitution they
                        // admit"). The walk covers both kinds.
                        Tri t = walk(*bs, want, 0);
                        if (t == Tri::Yes) { ok = true; break; }
                        if (t == Tri::Unknown) undecided = true;
                    } else {
                        // A class requirement: a bound naming that class or
                        // a class derived from it (§14.2 line 2391).
                        if (bs->kind != ast::TypeDeclKind::Class) continue;
                        Tri t = walk(*bs, want, 0);
                        if (t == Tri::Yes) { ok = true; break; }
                        if (t == Tri::Unknown) undecided = true;
                    }
                }
                if (undecided) ok = true;
            } else if (c.kind == "class") {
                ok = classGuaranteed(items);
                spelled = "class";
            } else if (c.kind == "notnull") {
                spelled = "notnull";
                ok = false;
                for (const ast::ConstraintItem* item : items)
                    if (item->kind == "class" || item->kind == "value" ||
                        item->kind == "notnull" || item->kind == "type")
                        ok = true;
            } else if (c.kind == "value") {
                spelled = "value";
                ok = false;
                for (const ast::ConstraintItem* item : items)
                    if (item->kind == "value") ok = true;
            } else if (c.kind == "new") {
                spelled = "new()";
                ok = false;
                for (const ast::ConstraintItem* item : items)
                    if (item->kind == "new") ok = true;
            } else {
                // sendable / hashable: a derived-property constraint is
                // guaranteed only by carrying the same constraint (§14.2).
                spelled = std::string(c.kind);
                ok = false;
                for (const ast::ConstraintItem* item : items)
                    if (item->kind == c.kind) ok = true;
            }
            if (ok) continue;
            ctx_.diagnostics().report(
                Severity::Error, ext.targetType->span.begin,
                "type argument `" + std::string(param) +
                "` does not satisfy the constraint `where " +
                std::string(param) + ": " + spelled + "` (\xC2\xA7""14.2): "
                "the extended type `" + std::string(tsym.name) +
                "` requires it of its parameter `" + std::string(gp->name) +
                "`, and an extension block's `where` clause must state it, "
                "since a block parameter inherits no constraint from the "
                "extended type (\xC2\xA7""26.4)");
        }
    }
}

// fix #10642 (§14.2, §26.4, Appendix A.3, v0.361): does this EXTENSION
// BLOCK's `where` clause name only the block's OWN type parameters?
//
// THE RULE. Appendix A.3's `GenericConstraints ::= "where" Identifier ":"
// Constraint ("," Constraint)* ","?` binds the constrained identifier to a
// type parameter, and §14.2's constraint is a requirement on the
// declaration's OWN parameters ("The `where` clause restricts the
// substitutions a type parameter accepts"). A clause naming any other
// identifier constrains NOTHING: the constraint is keyed by parameter NAME
// (SymbolCollection's `collectGenericParams` re-keys each clause onto the
// parameter symbol of the same name), so a clause whose name matches no
// parameter finds no parameter and is dropped — the declaration then admits
// exactly the type arguments the author believed the clause excluded.
//
// The sibling rule for the OTHER declaration kinds is #10636's
// `Resolver::checkGenericConstraintTargets` (src/sema/TypeResolution_Checks.cpp),
// which refuses a clause whose constrained identifier is not one of the
// declaration's OWN type parameters with the ORDINARY unresolved-name error
// `unresolved type name `X``. This is that rule's extension-block arm.
//
// THE BLOCK'S OWN PARAMETERS. An extension block has NO `genericParams` of
// its own — `ast::ExtensionDecl` (src/ast/Node.hpp) carries no such field,
// and `ExtensionSymbol`'s own `genericParams` is empty per A.3
// (src/sema/Symbol.hpp). The block's parameters are the names its HEAD
// binds, and §26.4's binding rule for a head is RECURSIVE: the head's type
// ARGUMENTS bind the names they mention, at any nesting depth through generic
// arguments — `extension IFoo<Box<T>>` binds `T`.
//
// The set is therefore read WHERE IT IS MADE: `Resolver::
// bindExtensionTargetTypeParams` — the one place §26.4's rule lives —
// registers each name the head binds in the block's scope as the house's
// generic-parameter MARKER (a null symbol, the same marker
// `resolveTypeDecl` uses for a type declaration's own parameters). The scope
// the binding filled IS the block's parameter set, so there is no second copy
// of the recognition rule to drift.
//
// The diagnostic is the ORDINARY unresolved-name error, on the same ground as
// the type-declaration arm: §26.4's exclusivity sentence ("This is the only
// implicit type-parameter binding in the language") and #6585's 2026-10-19
// ruling make a name that binds nothing in a `where` clause's parameter
// position an unresolved name, not a fresh parameter.
//
// The diagnostic lands on the DECLARATION, not on the clause: the AST carries
// no location for an individual `where` clause (`ast::GenericConstraint`,
// src/ast/Node.hpp, has no span of its own), and adding one would change a
// header every translation unit includes — a machine-wide rebuild for a
// diagnostic's column. The message names the offending identifier, which is
// what the reader needs.
static void checkExtensionConstraintTargets(
    SemaContext& ctx, const ast::ExtensionDecl& ext,
    const std::unordered_map<std::string_view, Symbol*>& boundParams) {
    if (ext.genericConstraints.empty()) return;
    std::unordered_set<std::string> reported;
    for (const ast::GenericConstraint& gc : ext.genericConstraints) {
        if (gc.typeParam.empty()) continue;
        if (boundParams.count(gc.typeParam) != 0) continue;
        // one diagnostic per offending identifier
        if (!reported.insert(std::string(gc.typeParam)).second) continue;
        ctx.diagnostics().report(
            Severity::Error, ext.span.begin,
            "unresolved type name `" + std::string(gc.typeParam) + "`");
    }
}

void Resolver::resolveTopDecl(const ast::TopDecl& decl, Scope* parent) {
    if (auto* td = dynamic_cast<const ast::TypeDecl*>(&decl)) {
        resolveTypeDecl(*td, parent);
    } else if (auto* alias = dynamic_cast<const ast::TypeAlias*>(&decl)) {
        Scope aliasScope;
        aliasScope.parent = parent;
        for (const auto& g : alias->genericParams) {
            // Register a temporary symbol for lookup; we don't need to
            // create a TypeSymbol stand-in because the alias body only
            // ever references the name.
            aliasScope.names[g.name] = nullptr; // marker for "is generic"
        }
        if (alias->aliasedType) {
            resolveType(*alias->aliasedType, &aliasScope);
        }
        for (const auto& gc : alias->genericConstraints) {
            for (const auto& item : gc.items) {
                if (item.typeArg) resolveType(*item.typeArg, &aliasScope);
            }
        }
    } else if (auto* ext =
                   dynamic_cast<const ast::ExtensionDecl*>(&decl)) {
        Scope extScope;
        extScope.parent = parent;
        // §26.4: a generic extension `extension Foo<T>` introduces T as a
        // type parameter scoped to the entire extension body (member
        // signatures, return types, param types, body locals, and
        // where-constraints). The grammar stores the generic args as part of
        // the target type (ast::Type::genericArgs), not in a separate
        // genericParams list. Bind each single-part generic arg (a bare name
        // like `T`) into extScope as a nullptr marker — the same sentinel
        // that resolveTypeDecl uses for TypeDecl::genericParams — so that
        // resolveNamed's "is this name a generic param?" walk finds it.
        // This must be done BEFORE resolving the target type so that T is
        // already in scope when the targetType itself is processed (e.g.
        // `IEnumerable<T>` must not error on T while resolving the `T` arg).
        //
        // §26.4/§26.5 (#1599): the walk must recurse into any generic arg
        // that is ITSELF a generic instantiation (e.g. `Array<byte>` or
        // `Array<T>` inside `IEnumerable<Array<byte>>` / `IEnumerable<Array<T>>`)
        // — such an arg's own head name (`Array`) is a CONCRETE instantiation
        // head, not a free type parameter, even though it is a bare
        // single-segment non-nullable name. See bindExtensionTargetTypeParams.
        if (ext->targetType) {
            // §26.4 (v0.303, #4448): track whether the function-slot
            // diagnostic has fired for THIS extension head; reset per
            // top-level `extension` so nested extensions each get their
            // own once-per-head budget.
            bool functionSlotDiagReported = false;
            bindExtensionTargetTypeParams(*ext->targetType, extScope, parent,
                                          functionSlotDiagReported);
        }
        // fix #10642 (§14.2, §26.4, Appendix A.3, v0.361): an EXTENSION
        // BLOCK's `where` clause names one of the BLOCK'S OWN type
        // parameters — the names its HEAD binds (§26.4) — and a clause
        // naming any other identifier constrains NOTHING.
        checkExtensionConstraintTargets(ctx_, *ext, extScope.names);
        // fix #5998 item 4 (§14.2 "A type parameter as the type argument",
        // case 1 / §26.4, v0.355): the block's `where` clause IS the
        // constraint set of the block's own parameters (§26.4), so it is
        // what decides a §14.2 constraint whose type argument is a block
        // parameter — `extension Channel<T> where T: sendable` names
        // `Channel<T>`, whose §30.15 element requirement the clause
        // states. Set for the head AND the members (a member's type may
        // name the block's parameter too), saved/restored like
        // currentMethodConstraints_.
        const std::vector<ast::GenericConstraint>* savedExtConstraints =
            currentExtensionConstraints_;
        currentExtensionConstraints_ = &ext->genericConstraints;
        // fix #10893 (§26.4 / §3.6 rule 2, v0.376): the block's DECLARATION,
        // for the sites recorded inside it — the §4.19 element chain reads
        // the block's parameter names from it (§26.4: the block's parameters
        // "count, for this rule, as parameters of each of its members").
        const ast::ExtensionDecl* savedExtDecl = currentExtensionDecl_;
        currentExtensionDecl_ = ext;
        if (ext->targetType) resolveType(*ext->targetType, &extScope);
        // fix #5549 (§26.4, v0.338): the head's block parameters are checked
        // against the extended type's constraints under the block's clause.
        if (ext->targetType) checkExtensionHeadConstraints(*ext, &extScope);
        // fix #4144 (§26.2, v0.295): reject a target kind the closed
        // extendable list excludes, before any member of the block is
        // resolved further or reaches codegen.
        rejectDisallowedExtensionTarget(*ext);
        for (const auto& gc : ext->genericConstraints) {
            for (const auto& item : gc.items) {
                if (item.typeArg) resolveType(*item.typeArg, &extScope);
            }
        }
        for (const auto& m : ext->members) {
            if (m) resolveMember(*m, &extScope);
        }
        currentExtensionConstraints_ = savedExtConstraints;
        currentExtensionDecl_ = savedExtDecl;
    } else if (auto* xb =
                   dynamic_cast<const ast::ExternBlock*>(&decl)) {
        // §32.12 clause 1 (v0.370): the FFI boundary owns its own refusal
        // for a `Ptr<T>` whose pointee is out of the FFI-pointee set
        // (`checkExternType`, which reads the same predicate and names the
        // extern method and the offending parameter), so the general gate
        // stands down inside an extern signature and one site never carries
        // two diagnostics.
        //
        // The boundary's own decision is order-INDEPENDENT: `Resolver::run`
        // resolves the extern blocks AFTER every other top-level declaration,
        // so the record's fields are resolved when the boundary asks.
        const bool savedInExternSignature = inExternSignature_;
        inExternSignature_ = true;
        for (const auto& d : xb->methods) {
            for (const auto& p : d.params) {
                if (p.type) {
                    resolveType(*p.type, parent);
                    // per §32.5: only FFI-compatible types may appear in an
                    // extern method signature. A parameter is never a return
                    // position, so the unit type `()` is not admitted here.
                    checkExternType(*p.type, /*returnPosition=*/false,
                                    std::string("parameter `") +
                                        std::string(p.name) + "`",
                                    parent, p.modifier);
                }
            }
            if (d.returnType) {
                resolveType(*d.returnType, parent);
                // per §32.5: the return slot may additionally be the unit
                // type `()`. (An omitted `: T` clause leaves returnType null
                // and is already a unit-returning method — §32.5.)
                checkExternType(*d.returnType, /*returnPosition=*/true,
                                "return type", parent);
            }
        }
        inExternSignature_ = savedInExternSignature;
    }
}

// fix #4047 (§27.8, v0.294): see the declaration comment in
// TypeResolution_impl.hpp for the full rationale. After the single forward
// pass over `src.topDecls` has resolved every top-level alias's
// `aliasedType` once, an outer alias whose target was an inner alias
// declared textually LATER sits with a `TypeRef::Kind::Named`,
// `declaration == nullptr` silent-unresolved state. Re-resolve every
// alias that matches that shape until either progress stops or the
// iteration cap is hit. A user-written alias cycle (A := B; B := A) is
// not a bug this fix is chartered to handle; the iteration cap makes the
// pass deterministic rather than infinite-looping, and the resulting
// still-unresolved state will surface as the same downstream diagnostic
// it does today.
void Resolver::resolveAliasForwardReferences(const ast::SourceFile& src,
                                              Scope* parent) {
    for (int iter = 0; iter < 32; ++iter) {
        bool anyResolved = false;
        for (const auto& decl : src.topDecls) {
            if (!decl) continue;
            auto* alias = dynamic_cast<const ast::TypeAlias*>(decl.get());
            if (!alias || !alias->aliasedType) continue;
            TypeRef* current = ctx_.resolvedType(*alias->aliasedType);
            // Only the buggy shape: Named with no declaration. Any other
            // shape (Primitive / Function / InlineArray / a Named that did
            // resolve) is left alone — re-running resolveType on a
            // correctly-resolved alias would just allocate a fresh TypeRef
            // and discard the old, costing nothing semantically but
            // producing no progress.
            if (!current) continue;
            if (current->kind != TypeRef::Kind::Named) continue;
            if (current->declaration != nullptr) continue;
            // fix #4105 (§27.8, v0.300): invalidate stale cache entries on
            // the alias node and its aliasedType node before calling
            // resolveType. The first forward pass caches the alias's own
            // TypeRef on the alias node (Kind::Named, TypeAliasSymbol) and
            // also caches an intermediate Kind::Named result on the
            // aliasedType node (e.g. for A:=B where B:=int, B's cache is
            // Kind::Named, B's TypeAliasSymbol from the resolveTopDecl call
            // for "type B := int" — the alias-transparency arm wrote the
            // Kind::Named result, not the final resolved type). Without
            // invalidation, resolveType below hits the stale cache and
            // returns without re-invoking resolveNamed, so the alias chain
            // never gets re-resolved through to the underlying type.
            // Invalidate the stale cache entry for the aliasedType node that
            // the first forward pass resolved to a Kind::Named / TypeAliasSymbol
            // entry.  The TypeAlias node itself (alias) is NOT a cache key —
            // only its aliasedType is.
            ctx_.setResolvedType(
                static_cast<const ast::Type*>(alias->aliasedType.get()),
                nullptr);
            // Rebuild the same per-alias generic-parameter scope that
            // resolveTopDecl used on the first pass, so a generic alias
            // (`type A<T> := B<T>;`) sees its own type parameter `T`
            // bound when the alias-transparency arm walks the inner
            // alias's aliasedType through it.
            Scope aliasScope;
            aliasScope.parent = parent;
            for (const auto& g : alias->genericParams) {
                aliasScope.names[g.name] = nullptr;
            }
            TypeRef* retried =
                resolveType(*alias->aliasedType, &aliasScope);
            if (retried && (retried->declaration != nullptr ||
                            retried->kind != TypeRef::Kind::Named)) {
                anyResolved = true;
            }
        }
        if (!anyResolved) return;
    }
}

void Resolver::resolveTypeDecl(const ast::TypeDecl& td, Scope* parent) {
    Scope typeScope;
    typeScope.parent = parent;
    // Resolve the outer TypeSymbol FIRST so we can attach NestedTypeSymbol
    // pointers when registering nested-type names in typeScope (fix C / #482).
    // Base types. Slice S5: cache the resolved TypeSymbols on the
    // declaring TypeSymbol so member lookup can walk them.
    TypeSymbol* tsym = nullptr;
    if (ctx_.module()) {
        for (Symbol* child : ctx_.module()->children) {
            if (auto* ts = dynamic_cast<TypeSymbol*>(child)) {
                if (ts->decl == &td) { tsym = ts; break; }
            }
        }
    }
    // §11.6 / §5.1 fix: for a nested type, the TypeSymbol lives inside the
    // outer type's member list as a NestedTypeSymbol::type, not in the module
    // children.  When the module-children scan above yields null, recover the
    // TypeSymbol from the enclosing type that is currently being resolved.
    // Without this, tsym stays null for nested types and baseTypes is never
    // populated, causing the §5.1 assignability walk to fail to find any base
    // class or interface — producing a spurious "not implicitly convertible"
    // error for any upcast from a nested class to its base/interface.
    if (!tsym && currentOuterType_) {
        for (Symbol* ms : currentOuterType_->members) {
            if (auto* nts = dynamic_cast<NestedTypeSymbol*>(ms)) {
                if (nts->type && nts->type->decl == &td) {
                    tsym = nts->type;
                    break;
                }
            }
        }
    }
    // §14.1 (fix #5393, v0.314): the names in one type-parameter list are
    // distinct.  Check for duplicate within this list before registering.
    for (std::size_t i = 0; i < td.genericParams.size(); ++i) {
        const auto& g = td.genericParams[i];
        for (std::size_t j = 0; j < i; ++j) {
            if (td.genericParams[j].name == g.name) {
                ctx_.diagnostics().report(
                    Severity::Error, td.span.begin,
                    "duplicate type parameter name `" +
                        std::string(g.name) +
                        "` in this type-parameter list (§14.1, v0.314)");
                break;
            }
        }
    }
    // Register the type's generic params + any nested types so members
    // can reference them.
    for (const auto& g : td.genericParams) {
        typeScope.names[g.name] = nullptr;  // marker for generic-param
    }
    // §11.3 / #482 fix C: register nested-type names with their actual
    // NestedTypeSymbol* (not nullptr). Storing nullptr for nested types
    // collided with the nullptr sentinel for generic params, causing
    // resolveNamed to mislabel a single-part nested-type reference inside
    // the outer class body as "generic param" (declaration=null). By storing
    // the real NestedTypeSymbol*, lookupName returns non-null for nested
    // types and the resolveNamed caller can distinguish the two cases.
    for (const auto& m : td.members) {
        if (auto* nt =
                dynamic_cast<const ast::NestedTypeMember*>(m.get())) {
            // fix #6728 (§14.1 *Type-parameter names*, §11.6, v0.340): a type
            // may not declare a nested type named like one of its own type
            // parameters, whatever the nested type's arity: the parameter has
            // no qualified spelling, so the nested type would silently replace
            // it in this body's scope. Rejected at the nested declaration, and
            // the registration below is skipped so the parameter stays the
            // name's meaning in the body and no use of it cascades.
            if (nt->decl) {
                bool clashesWithParam = false;
                for (const auto& g : td.genericParams) {
                    if (g.name == nt->decl->name) {
                        clashesWithParam = true;
                        break;
                    }
                }
                if (clashesWithParam) {
                    ctx_.diagnostics().report(
                        Severity::Error, nt->decl->span.begin,
                        std::string("nested type `") +
                            std::string(nt->decl->name) +
                            "` takes the name of its enclosing type's type "
                            "parameter `" + std::string(nt->decl->name) +
                            "`; a type may not declare a nested type named "
                            "like one of its own type parameters, whatever the "
                            "nested type's arity \xe2\x80\x94 rename one of "
                            "the two (\xc2\xa7""14.1, v0.340)");
                    continue;
                }
            }
            if (nt->decl && tsym) {
                // Find the NestedTypeSymbol in the outer type's member list.
                NestedTypeSymbol* nts = nullptr;
                for (Symbol* ms : tsym->members) {
                    if (auto* candidate =
                            dynamic_cast<NestedTypeSymbol*>(ms)) {
                        if (candidate->name == nt->decl->name) {
                            nts = candidate;
                            break;
                        }
                    }
                }
                // Store the NestedTypeSymbol* so resolveNamed can extract
                // ->type. A local type is not a NestedTypeSymbol and is not
                // registered here; it is handled by resolveTypesInStmt's loop.
                if (nts) typeScope.names[nt->decl->name] = nts;
            }
        }
    }
    // §14.2: track the type whose body we're resolving, so a deferred
    // generic-param argument inside an inner instantiation (`C<W>`) can be
    // attributed to its owning type (Box) and re-checked at Box's concrete
    // instantiation sites. Save/restore around the body so a nested type
    // restores its enclosing type's value on exit.
    TypeSymbol* savedOuter = currentOuterType_;
    if (tsym) currentOuterType_ = tsym;
    // fix #6968: the type declaration whose body is being resolved (see
    // resolveNamed's §21.10 arm).
    const std::vector<ast::GenericParam>* savedTypeDeclParams =
        currentTypeDeclGenericParams_;
    currentTypeDeclGenericParams_ = &td.genericParams;
    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): pair this body's
    // scope with the type that owns it, so `lookupBareTypeName` can tell a
    // scope that CARRIED a name from a type that DECLARES one. Pushed and
    // popped with `currentOuterType_`, and `typeBodyScopes_` is exactly
    // innermost-LAST, the order §2.7's paragraph gives.
    if (tsym) typeBodyScopes_.emplace_back(&typeScope, tsym);
    // Slice S10: a class has at most one class-kind base; the
    // rest must be interfaces. Records and enums don't take
    // base classes (we don't enforce here — that's a separate
    // syntactic/structural check).
    std::size_t classBaseCount = 0;
    // §10.3 (fix #4565): "The colon list is one list ... if its first item
    // resolves to one of [the eight underlying-type] types, that item is the
    // underlying type ...; otherwise the underlying type is `int` and every
    // item names an interface." Only the list's FIRST item (index 0) may
    // supply the underlying type, and only when it is one of the eight
    // INTEGER primitive kinds — not any of PrimitiveType's other values
    // (`double`, `float`, `decimal`, `bool`, `char`, `string`, `Object`).
    std::size_t colonIndex = 0;
    auto isEnumUnderlyingPrimitive = [](PrimitiveType p) {
        switch (p) {
            case PrimitiveType::Byte:  case PrimitiveType::SByte:
            case PrimitiveType::Short: case PrimitiveType::UShort:
            case PrimitiveType::Int:   case PrimitiveType::UInt:
            case PrimitiveType::Long:  case PrimitiveType::ULong:
                return true;
            default: return false;
        }
    };
    // §21.10 member-signature rule: the base/interface list and the generic
    // constraints are member-signature positions of this declaration — "base/
    // interface positions" and "generic-constraint" in the rule's own list —
    // so a local type's name may not appear in either. Set for the header walk
    // below; the member walk that follows goes through resolveMember, which
    // sets the same flag for its own reasons.
    const bool savedInSigHeader = inMemberSignature_;
    inMemberSignature_ = true;
    for (const auto& bt : td.baseTypes) {
        if (!bt) { ++colonIndex; continue; }
        TypeRef* ref = resolveType(*bt, &typeScope);
        // §10.3 (#740, fix #4565): an enum's base type is its underlying
        // integer type (a primitive, e.g. `: long`), which does NOT resolve
        // to a TypeSymbol declaration and so is not a `baseTypes` entry.
        // Record it on the enum's TypeSymbol so codegen lowers the enum to
        // the right integer width. Pre-fix, this fired for ANY colon-list
        // position and ANY Primitive kind — `enum Ratio: double` (`double`
        // is Kind::Primitive but not one of the eight) was silently carried
        // into codegen as the underlying type, and enum equality's
        // unconditional `CreateICmpEQ` then emitted `icmp eq double`, which
        // fails IR verification (#4565's measured repro).
        if (tsym && td.kind == ast::TypeDeclKind::Enum && colonIndex == 0 &&
            ref && ref->kind == TypeRef::Kind::Primitive &&
            isEnumUnderlyingPrimitive(ref->primitive)) {
            tsym->enumUnderlyingType = ref;
        } else if (tsym && td.kind == ast::TypeDeclKind::Enum &&
                   colonIndex == 0 && ref &&
                   ref->kind != TypeRef::Kind::Error &&
                   !(ref->kind == TypeRef::Kind::Named &&
                     (!ref->declaration ||
                      ref->declaration->kind ==
                          ast::TypeDeclKind::Interface))) {
            // The "otherwise" branch's first-item failure (§10.3, v0.306):
            // the head is neither an admissible underlying-type keyword nor
            // an interface (a class, a record, another enum, or a
            // non-integer primitive like `double`). Per the spec's own
            // ruling (changelog: "§10.3's colon-list fallback names the
            // underlying-type fact"), the diagnostic names the
            // underlying-type fact rather than the literally-failing "not
            // an interface" — a conformance case pins the rejection, not
            // the wording (Appendix D).
            std::string spelling = "?";
            if (bt->name && !bt->name->parts.empty())
                spelling = std::string(bt->name->parts.back());
            ctx_.diagnostics().report(
                Severity::Error, bt->span.begin,
                std::string("enum `") + std::string(td.name) +
                "`'s underlying type `" + spelling + "` is not one of the "
                "eight admissible underlying types — byte, sbyte, short, "
                "ushort, int, uint, long, ulong — or their reserved "
                "PascalCase aliases, and is not an interface (§10.3)");
        }
        // §12 / §31.4 (#2950): a BUILT-IN exception base resolves to a Named
        // TypeRef with `declaration == nullptr` — it has no user TypeSymbol —
        // so the `baseTypes`/`baseTypeRefs` push below can never record it and
        // the module metadata built from `baseTypeRefs` never carried it. That
        // is why the §31.4 header is part of the class's LAYOUT but was
        // invisible to every consumer without an AST in hand, i.e. to the whole
        // importing side. Record it here, on the symbol, where local and
        // imported types can be asked the same question. The `!ref->declaration`
        // gate is what keeps a USER class that happens to be named `Exception`
        // (which does resolve to a declaration) from being mistaken for the
        // built-in — the AST-name walks this replaces had no such guard.
        if (tsym && td.kind == ast::TypeDeclKind::Class &&
            tsym->builtinExceptionBase.empty() && bt->name &&
            !bt->name->parts.empty() &&
            !(ref && ref->kind == TypeRef::Kind::Named && ref->declaration)) {
            //
            // fix #6118 (§31.4 / §27.8 / §2.2, v0.376): the name recorded is
            // the base's RESOLVED head, not the spelling the source wrote. A
            // base class named through a TYPE ALIAS — `type EAlias :=
            // IOException; class MyEx : EAlias` — names the built-in
            // `IOException` itself: §27.8 says "a type alias is a pure synonym
            // — it does not create a new type", and §2.2 says "identity,
            // equality, and method dispatch all see through the alias". This
            // field IS the class's §31.4 base for every consumer (the LAYOUT's
            // header, the member surface, the runtime descriptor chain, the
            // vtable chain), so reading the spelling left the class with NO
            // built-in base at all.
            //
            // MEASURED on the base (r30-c1 @ 026880a83): the class inherited
            // NOTHING — `e.Message` was rejected ("no member `Message` on type
            // `MyEx` (§11.3, §12.1)"), `e is IOException` answered `False`,
            // and the class was laid out WITHOUT the §31.4 header, so the
            // upcast `var a: IOException := e;` read the header's field at an
            // offset the object did not have: a SEGFAULT (SIGSEGV) at run
            // time.
            //
            // The head is read through `namedTypeSimpleName` — the ONE
            // alias-transparent simple-name read (sema/BuiltinInterfaceAncestors.hpp,
            // fix #4570's leg for §27.8) — and not through a second reader
            // written here. For a base spelled directly the read is the
            // spelling, unchanged.
            std::string_view bn = namedTypeSimpleName(ref);
            if (!bn.empty() && common::isBuiltinExceptionName(bn))
                tsym->builtinExceptionBase = std::string(bn);
        }
        // §12.4 (v0.338, #5636): a compiler-known class is a valid base only
        // where its text opens it to user subclasses. A built-in base resolves
        // with no user TypeSymbol (`declaration == nullptr`), so the rule keys
        // on the simple name against the registry's closed set; a user class
        // of the same name resolves to a declaration and is not reached here.
        //
        // fix #11193 (§12.4 / §27.8, v0.376): the name compared is the base's
        // RESOLVED head, not the spelling the source wrote. A base class
        // named through a type alias — `type SBAlias := StringBuilder; class
        // Bad : SBAlias` — names the SAME closed class as `class Bad :
        // StringBuilder`, and §27.8 makes the alias "a pure synonym — it does
        // not create a new type": the alias must not be an escape hatch from
        // §12.4. MEASURED on the base (r30-c1 @ 026880a83): the declaration
        // was ACCEPTED (the spelling `SBAlias` is in no closed set), so a
        // class that inherits a closed built-in slipped in — and the §5.1
        // conversion arm, once it resolves the alias too, would then have
        // read that class as a `StringBuilder`. The head is read through
        // `namedTypeSimpleName` — the ONE alias-transparent simple-name read
        // (sema/BuiltinInterfaceAncestors.hpp) — and not through a second
        // reader written here.
        if (td.kind == ast::TypeDeclKind::Class && ref &&
            ref->kind == TypeRef::Kind::Named && !ref->declaration) {
            const std::string_view bn = namedTypeSimpleName(ref);
            if (!bn.empty() && isClosedCompilerKnownClass(bn)) {
                ctx_.diagnostics().report(
                    Severity::Error, bt->span.begin,
                    std::string("cannot inherit from compiler-known class `") +
                    std::string(bn) + "`: it is closed to inheritance, as a "
                    "`sealed` class is, because its text does not open it to "
                    "user subclasses (only Encoding, Stream, TextReader, "
                    "TextWriter and the built-in exception types are opened) "
                    "(§12.4, §31.4)");
            }
        }
        // §9.8 / §18.5 / §21.4 / §14.2 (#3139, family F1 of #3152): a declared
        // base that resolves to NO user TypeSymbol cannot ride the parallel
        // `baseTypes`/`baseTypeRefs` pair just below — `baseTypes` has nothing
        // to hold — so the `if (ref->declaration)` guard drops it on the LOCAL
        // side too, and `MetaTypeDecl::baseTypes` (built from `baseTypeRefs`)
        // never carried it either. That is every compiler-provided interface:
        // ISerializable, IDeserializable, IFormattable, IEnumerable<T> and the
        // §4 collection family. Record it on the symbol, in its own list, where
        // a local and an imported type can be asked the same question —
        // exactly what #2950 did for the built-in exception base one block up.
        // See TypeSymbol::nonSymbolBaseRefs for what a wrong answer measured as.
        //
        // The rule is STRUCTURAL — "resolved to something with no user
        // declaration", i.e. precisely the complement of what the guard below
        // keeps — rather than a hand-listed set of built-in names, so the two
        // cannot drift apart. That also means an enum's §10.3 primitive
        // underlying base and (on an already-erroring program) an unresolved
        // base land here; both callers of `nonSymbolBaseRefsOf` treat a
        // non-Named entry as "closure incomplete", which is the behaviour the
        // AST base walks they replace already had.
        if (tsym && ref) {
            bool already = false;
            for (const TypeRef* seen : tsym->nonSymbolBaseRefs)
                if (seen == ref) { already = true; break; }
            if (!already &&
                !(ref->kind == TypeRef::Kind::Named && ref->declaration))
                tsym->nonSymbolBaseRefs.push_back(ref);
        }
        if (tsym && ref && ref->kind == TypeRef::Kind::Named &&
            ref->declaration) {
            tsym->baseTypes.push_back(ref->declaration);
            tsym->baseTypeRefs.push_back(ref);  // preserve generic args
            TypeSymbol* base = ref->declaration;
            // Slice S9: a sealed class cannot be inherited from.
            if (base->kind == ast::TypeDeclKind::Class) {
                ++classBaseCount;
                if (td.kind == ast::TypeDeclKind::Class &&
                    classBaseCount > 1) {
                    ctx_.diagnostics().report(
                        Severity::Error, bt->span.begin,
                        std::string("class `") + std::string(td.name) +
                        "` already has a base class; only the "
                        "first base may be a class (single-"
                        "inheritance — §11.1)");
                }
                bool sealed = false;
                bool baseAbstract = false;
                for (auto mod : base->modifiers) {
                    if (mod == "sealed") sealed = true;
                    else if (mod == "abstract") baseAbstract = true;
                }
                const bool baseClosed = typeIsClosed(base);
                // §11.7 (v0.242, #3052): a `closed` class is a *closed
                // abstract class* — it may be inherited from within its
                // declaring module, but not across module boundaries
                // ("Classes derived from a `closed` base must be declared in
                // the same module; the compiler rejects subclasses in other
                // modules"). This is the spec's recommended closed-hierarchy
                // idiom for exhaustive `case` matching (§19.6), so a
                // same-module subclass must be accepted; only a cross-module
                // subclass is rejected. The current module owns every
                // locally-declared type, so a base flagged `isImported`
                // (reconstructed from a dependency's metadata, §2.5) is from
                // another module; a non-imported base is same-module.
                //
                // Through v0.241 the same semantics were spelled as the
                // modifier PAIR `sealed abstract`; that spelling is now
                // rejected at the declaration (checkClassModifierCombinations),
                // and the pair arm here is kept only so a program that carries
                // both errors reports the inheritance one at the same place it
                // always did rather than silently changing shape.
                //
                // Plain `sealed` (non-abstract, non-`closed`) keeps the §12.4
                // rule: it can never be inherited from, same module or not.
                if (baseClosed) {
                    if (ctx_.isImported(base)) {
                        ctx_.diagnostics().report(
                            Severity::Error, bt->span.begin,
                            std::string("cannot inherit from `closed` class `") +
                            std::string(base->name) +
                            "` declared in another module; a `closed` class "
                            "may be subclassed only within its declaring "
                            "module (§11.7)");
                    }
                    // else: same-module subclass of a `closed` base —
                    // permitted (§11.7).
                } else if (sealed) {
                    if (baseAbstract) {
                        if (ctx_.isImported(base)) {
                            ctx_.diagnostics().report(
                                Severity::Error, bt->span.begin,
                                std::string("cannot inherit from `sealed "
                                            "abstract` class `") +
                                std::string(base->name) +
                                "` declared in another module; a closed "
                                "abstract class may be subclassed only "
                                "within its declaring module (§11.7)");
                        }
                        // else: same-module subclass of a closed abstract
                        // base — permitted (§11.7).
                    } else {
                        ctx_.diagnostics().report(
                            Severity::Error, bt->span.begin,
                            std::string("cannot inherit from sealed class `") +
                            std::string(base->name) + "` (§12.4)");
                    }
                }
            }
        }
        ++colonIndex;
    }
    // Generic constraints.
    for (const auto& gc : td.genericConstraints) {
        for (const auto& item : gc.items) {
            if (item.typeArg) resolveType(*item.typeArg, &typeScope);
        }
    }
    // End of the declaration HEADER: the base/interface list and the generic
    // constraints above were the header's member-signature positions. Restore
    // here rather than at the end of resolveTypeDecl so the flag cannot leak
    // past this declaration into an unrelated later one; resolveMember re-sets
    // it for each member's own signature.
    inMemberSignature_ = savedInSigHeader;
    // Positional fields (records).
    for (const auto& pf : td.positionalFields) {
        if (pf.type) resolveType(*pf.type, &typeScope);
        // fix #3742 (§22.5 "Optional parameters and named arguments" /
        // §22.10 "primary constructors", v0.286): the parameter's `:= Expr`
        // DEFAULT is an expression position of the class HEADER, and nothing
        // walked it either — the same gap, the same wild pointer. Measured on
        // f517ddb: `class Holder(a: int, owned r: Res := new Res(77))` with `r`
        // read in a body position SEGV'd on `new Holder(5)`. See the
        // `primaryBaseCtorArgs` loop just below for the whole mechanism; these
        // two are the header's only expression positions and they land
        // together.
        if (pf.defaultValue) resolveTypesInExpr(*pf.defaultValue, &typeScope);
        // fix #4601 (§22.10, v0.315): a function-typed `scoped` primary-ctor
        // parameter is rejected (§28.14 — its capture field would be a `scoped`
        // field, whose obligations §28.14 states over a declared field); a class-
        // or interface-typed `scoped` parameter is admitted and captured as a
        // non-owned private field. The parser removed the v0.180 blanket
        // rejection so class/interface types pass through; this branch checks
        // whether the resolved type is function (reject), class/interface (admit),
        // or other (reject with the standard scoped diagnostic).
        // Records have no modifiers (parsePositionalFieldList) so this branch is
        // a no-op for them.
        // NOTE: checkScopedIsFunctionTyped does the OPPOSITE — it accepts
        // function types — so we inline the type check directly here rather
        // than reuse that function.
        if (td.kind == ast::TypeDeclKind::Class &&
            pf.modifier == "scoped" && pf.type) {
            TypeRef* rt = ctx_.resolvedType(*pf.type);
            if (!rt) rt = resolveType(*pf.type, &typeScope);
            if (rt && rt->kind != TypeRef::Kind::Error) {
                if (rt->kind == TypeRef::Kind::Function) {
                    // Function type: rejected — use a regular constructor.
                    ctx_.diagnostics().report(
                        Severity::Error, pf.loc,
                        std::string("`scoped` is not permitted on a function-typed "
                                    "primary-constructor parameter (§22.10) — the "
                                    "scoped-storage contract (§28.14) needs an "
                                    "explicitly declared field; use a regular "
                                    "constructor instead; parameter `") +
                        std::string(pf.name) + std::string("`"));
                } else if (rt->kind == TypeRef::Kind::Named && rt->declaration &&
                           !rt->declaration->isValueBuiltin &&
                           (rt->declaration->kind == ast::TypeDeclKind::Class ||
                            rt->declaration->kind == ast::TypeDeclKind::Interface)) {
                    // Class or interface type: admitted.
                } else {
                    // Any other type: rejected with the standard diagnostic.
                    ctx_.diagnostics().report(
                        Severity::Error, pf.loc,
                        std::string("`scoped` is valid only on a function-typed, "
                                    "class-typed, or interface-typed parameter "
                                    "(§22.3, §28.14); `") +
                        std::string(pf.name) + "` is none of those");
                }
            }
        }
    }
    // fix #3742 (§22.10 "When a class with a primary constructor has a base
    // class, the base call appears in the inheritance clause" / §22.8 step 1
    // "The base or chained constructor call", v0.286): the inheritance-clause
    // base call's ARGUMENT expressions.
    //
    // An `ast::Type` node NESTED INSIDE an expression is resolved only by
    // `resolveTypesInExpr` — which is exactly why issue #163 added that call
    // for a field initializer one function down (`resolveMember`, whose
    // comment names `new T()` as the reason). Nothing walked
    // `primaryBaseCtorArgs`, so in `class Derived(a: int): Base(new Res(a))`
    // the `Res` type node stayed unresolved; `ExprTC`'s NewExpr arm READS
    // `ctx_.resolvedType(*ne->type)` (it never writes it) and therefore
    // attached no exprType, and codegen's `lowerNew` returns nullptr the
    // moment that read is null. `prePopulateBasePositionalFields` then took
    // its `if (!v) { baseArgVals.clear(); break; }` arm, so the argument was
    // silently NEVER EVALUATED and the base's positional slot kept its calloc
    // zero. Measured on f517ddb: the §11.1 ResourceHolder shape printed
    // `made=0 live=0` (the `new` never ran at all), and the body-referenced
    // shape SEGV'd reading the zero slot as a pointer.
    //
    // Only an argument CARRYING a type node was affected — which is why an
    // arithmetic, literal, interpolated-string or method-call argument of the
    // very same class type always worked (measured: `Base(Fact.Make(a))`
    // returns the right object). The discriminator is the unresolved type
    // node, not the argument's type.
    //
    // `&typeScope` is the scope `ExprTC` already type-checks these same
    // arguments in (ExprTypecheck.cpp's `primaryBaseCtorArgs` visit, #873):
    // a primary-constructor parameter is reachable there as a positional
    // FieldSymbol of the enclosing type.
    for (const auto& arg : td.primaryBaseCtorArgs) {
        if (arg.value) resolveTypesInExpr(*arg.value, &typeScope);
    }
    // §35.1 (v0.200, #2045): choice cases' payload fields — same Param shape
    // as record positional fields. Resolved here so the §35.4 classifier
    // (common/OwnershipFacts.cpp) and downstream §35.5 matching / §35.3
    // construction can read each payload's resolved type through
    // ctx_.resolvedType(*pf.type).
    for (const auto& cc : td.choiceCases) {
        for (const auto& pf : cc.payload) {
            if (pf.type) resolveType(*pf.type, &typeScope);
            // §35.1 (v0.334): "The `owned` payload marker's admissibility
            // follows §28.1's type requirement verbatim: admissible on class
            // types, interface types, and bare type parameters;
            // admitted-but-redundant on move-only value types; a compile
            // error on any other type." §28.1 lists choice payloads among
            // its admissible positions and clause 2 makes `owned` on a
            // primitive / `string` / `Type` / function type / record / enum /
            // non-owning inline array / unit type a compile error.
            //
            // Payload fields were never wired through that check (the same
            // gap #4685 closed for class `owned` FIELDS — see the field
            // branch in resolveMember below), so the class-side admission
            // silently accepted every inadmissible payload type.
            //
            // Unlike the class-FIELD branch, there is no §28.5 double-marking
            // carve-out to make room for here: a non-owning inline array
            // payload is rejected and an owning one is admitted-but-redundant
            // by §28.1's own move-only clause, which is exactly what
            // checkOwnedDeclType's InlineArray arm already implements. So the
            // payload position defers to that machinery wholesale.
            if (pf.modifier == "owned" && pf.type) {
                if (const TypeRef* rt = ctx_.resolvedType(*pf.type))
                    checkOwnedDeclType(
                        rt, pf.loc,
                        std::string("payload `") + std::string(pf.name) +
                            "` of case `" + std::string(cc.name) + "`");
            }
        }
    }
    // SerializedClassClause polymorphic case types.
    if (td.serializedClass) {
        for (const auto& pc : td.serializedClass->polyCases) {
            if (pc.type) resolveType(*pc.type, &typeScope);
        }
    }
    // Members.
    //
    // §21.10 member-signature rule: pre-collect the local-type names declared
    // in this declaration's member bodies BEFORE any member signature is
    // walked. A member's own signature is resolved before its body, and a
    // member declared earlier in the body is resolved before a later
    // method's body at all — so for the enclosing method's own return/
    // parameter types and for any earlier-declared member, the local type's
    // TypeSymbol does not exist yet and the name would otherwise fall through
    // to the generic "unresolved type name" instead of this rule's diagnostic.
    localTypeNamesInDecl_.clear();
    for (const auto& m : td.members) {
        if (!m) continue;
        if (auto* md = dynamic_cast<const ast::MethodDecl*>(m.get()))
            collectLocalTypeNamesIn(md->stmts);
        else if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(m.get()))
            collectLocalTypeNamesIn(cd->body);
        else if (auto* dd = dynamic_cast<const ast::DestructorDecl*>(m.get()))
            collectLocalTypeNamesIn(dd->body);
        else if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m.get()))
            for (const auto& acc : pd->accessors)
                collectLocalTypeNamesIn(acc.stmts);
    }
    for (const auto& m : td.members) {
        if (m) resolveMember(*m, &typeScope);
    }
    // Enum constants don't carry types syntactically (their `:= value`
    // is a Const expression; types come from the underlying-int).
    currentOuterType_ = savedOuter;  // §14.2: restore enclosing-type context
    currentTypeDeclGenericParams_ = savedTypeDeclParams;
    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): `resolveTypeDecl`
    // has a single exit (verified: every `return` between the body-scope push
    // above and here belongs to a lambda or a switch arm), so this pop is
    // unconditional.
    if (tsym) typeBodyScopes_.pop_back();
}

// §21.10: the `TypeSymbol::localPlace` of a local type `typeName` whose
// declaration is being resolved now.
std::string Resolver::localTypePlace(const TypeSymbol* owner,
                                     std::string_view typeName) const {
    std::string member;
    const std::vector<ast::Param>* params = nullptr;
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(currentMember_)) {
        member = std::string(md->name);
        if (!md->genericParams.empty())
            member += "." + std::to_string(md->genericParams.size());
        params = &md->params;
    } else if (auto* od =
                   dynamic_cast<const ast::OperatorDecl*>(currentMember_)) {
        member = "operator " + std::string(od->opToken);
        params = &od->params;
    } else if (auto* cd =
                   dynamic_cast<const ast::ConstructorDecl*>(currentMember_)) {
        member = cd->isStatic ? "static constructor" : "constructor";
        params = &cd->params;
    } else if (dynamic_cast<const ast::DestructorDecl*>(currentMember_)) {
        member = "destructor";
    } else if (auto* pd =
                   dynamic_cast<const ast::PropertyDecl*>(currentMember_)) {
        member = std::string(pd->name);
        params = &pd->indexerParams;
    } else if (auto* fd =
                   dynamic_cast<const ast::FieldDecl*>(currentMember_)) {
        member = std::string(fd->name);
    }
    if (params) {
        std::vector<SignatureParam> sig;
        for (const ast::Param& p : *params)
            sig.push_back({p.modifier,
                           p.type ? ctx_.resolvedType(*p.type) : nullptr});
        member += "(" + memberSignatureKeyText(sig) + ")";
    }
    const std::string prefix = encodeForSymbolName(member) + "#";
    std::size_t earlier = 0;
    if (ctx_.module())
        for (const Symbol* child : ctx_.module()->children) {
            auto* ts = dynamic_cast<const TypeSymbol*>(child);
            if (ts && ts->isLocalType && ts->name == typeName &&
                ts->localOwner == owner && ts->localPlace.starts_with(prefix))
                ++earlier;
        }
    return prefix + std::to_string(earlier);
}

void Resolver::resolveMember(const ast::Member& m, Scope* parent) {
    // Saved, because a local type's own members are resolved inside a member.
    struct MemberGuard {
        const ast::Member*& slot; const ast::Member* saved;
        ~MemberGuard() { slot = saved; }
    } memberGuard{currentMember_, currentMember_};
    currentMember_ = &m;
    // fix #5111 (§14.6, v0.307): each member's body is walked exactly once
    // here (resolveMember is not re-entrant for a single member), so
    // clearing the annotated-locals side table on entry scopes it to THIS
    // member and prevents a local name from one method/operator/constructor
    // leaking into the next one's self-edge lookup. See
    // currentAnnotatedLocals_'s own declaration comment for the full
    // rationale of the table itself.
    currentAnnotatedLocals_.clear();
    // §21.10 member-signature rule: this whole member's DECLARED types — the
    // field/property/const/event type, the parameter and return types, the
    // generic constraints, the indexer parameters — are member-signature
    // positions, where a local type's name may not appear. The member's BODY
    // is not, and every body reaches resolveTypesInBody / resolveTypesInExpr,
    // which clear the flag again (see inMemberSignature_'s declaration).
    const bool savedInSig = inMemberSignature_;
    inMemberSignature_ = true;
    struct SigGuard {
        Resolver* r; bool saved;
        ~SigGuard() { r->inMemberSignature_ = saved; }
    } sigGuard{this, savedInSig};
    if (auto* fd = dynamic_cast<const ast::FieldDecl*>(&m)) {
        if (fd->type) resolveType(*fd->type, parent);
        // per §28.14 (v0.175): a `scoped` FIELD must be function-typed.
        for (std::string_view mod : fd->modifiers) {
            if (mod == "scoped") {
                checkScopedIsFunctionTyped(fd->type.get(), parent, fd->name,
                                           "field", fd->span.begin);
            }
        }
        // §28.5 / §28.1 (v0.300, #4685): validate the declared type of an
        // `owned` FIELD at the declaration site. §28.5 restricts the
        // declared type of an `owned` slot to class, interface, or bare type
        // parameter — runtime-managed reference types (`string`,
        // `Type`, function types) and value types carry no disposal
        // obligation to transfer (§28.9). Two inline-array shapes are
        // distinct cases:
        //   - non-owning `[N]T` / `[N]T?` (no slot marker): slots hold
        //     borrows; the field-level `owned` is meaningless — reject
        //     (the spec calls this "the array's slots hold borrows; there
        //     is no per-slot ownership to manage").
        //   - owning `[N owned]T` / `[N owned]T?`: the type-level `owned`
        //     slot marker already conveys the obligation (the class's
        //     generated Dispose disposes each slot, §28.4 step 2). A
        //     separate field-level `owned` is a double-marking error
        //     (§28.5 bullet 6: "Writing `private owned slots: [N owned]
        //     Connection?;` is rejected as a double-marking error").
        //
        // The equivalent check for parameters/returns lives in
        // checkOwnedDeclType (§28.1 "Type requirement", v0.193). Field
        // declarations were never wired through that check, so the
        // class-side admission silently accepted runtime-managed and
        // value-typed fields (s28_5_0002 string / s28_5_0004 function /
        // s28_5_0006 non-owning inline-array / s28_5_0009 owning inline-
        // array field-modifier cases).
        //
        // Records already have their own restriction at
        // TypeResolution_Checks.cpp's checkRecordRestrictions (~line
        // 2072), which rejects any `owned` field on a record outright
        // before this check would fire — so this branch is class-side.
        bool isOwnedField = false;
        for (std::string_view mod : fd->modifiers) {
            if (mod == "owned") { isOwnedField = true; break; }
        }
        if (isOwnedField && fd->type) {
            const TypeRef* rt = ctx_.resolvedType(*fd->type);
            if (rt) {
                if (rt->kind == TypeRef::Kind::InlineArray) {
                    if (rt->arrayOwned) {
                        // §28.5 bullet 6: owning-inline-array field with the
                        // `owned` field modifier is a double-marking error.
                        // The type-level marker already enrolls the field in
                        // §28.4 step 2's per-slot dispose pass.
                        ctx_.diagnostics().report(
                            Severity::Error, fd->span.begin,
                            std::string("field `") + std::string(fd->name) +
                            "` of class declares both the `owned` field "
                            "modifier and an owning-inline-array type "
                            "`[N owned]T?` — the type-level `owned` slot "
                            "marker already conveys the obligation "
                            "(§28.4 step 2 disposes each non-null slot), so "
                            "the field-level `owned` is a double-marking "
                            "error (§28.5). Drop the field modifier; the "
                            "inline-array's slot marker is the only "
                            "marker the field needs");
                    } else {
                        // §28.5 bullet 5: inline-array without the slot
                        // marker may not be `owned` — slots hold borrows
                        // (or value-typed copies), no per-slot obligation.
                        ctx_.diagnostics().report(
                            Severity::Error, fd->span.begin,
                            std::string("field `") + std::string(fd->name) +
                            "` of class is `owned` but its inline-array "
                            "type `[N]T` / `[N]T?` lacks the `owned` slot "
                            "marker — an inline-array field without the "
                            "slot marker holds borrows in its slots, so "
                            "the field-level `owned` has no slot "
                            "obligation to manage (§28.5). Either add the "
                            "`owned` slot marker to make the slots own "
                            "their contents (`[N owned]T?`), or drop the "
                            "field-level `owned` modifier");
                    }
                } else if (rt->kind == TypeRef::Kind::Named &&
                           rt->declaration &&
                           rt->declaration->kind == ast::TypeDeclKind::Choice &&
                           common::classifyChoiceType(rt, ctx_) ==
                               common::ChoiceClassification::ValueLike) {
                    // §28.5 bullet 1 (v0.338): the `owned` field modifier is
                    // marked only on a class or interface field, or admitted-
                    // but-redundant on an owning-choice field. A value-
                    // classified choice is neither, so the marker is rejected.
                    // Field-only: checkOwnedDeclType also serves parameters,
                    // returns and lambdas, where §28.1 governs.
                    ctx_.diagnostics().report(
                        Severity::Error, fd->span.begin,
                        std::string("field `") + std::string(fd->name) +
                        "` of class is `owned` but its type is a value-"
                        "classified choice — a value type with no disposal "
                        "obligation to transfer. The `owned` field modifier "
                        "marks only class and interface fields (§28.5); drop "
                        "the modifier, the choice is an ordinary copyable "
                        "value");
                } else {
                    // Non-inline-array case: defer to checkOwnedDeclType's
                    // §28.1 type-requirement machinery for `string`,
                    // `Type`, function types, value-type builtins, enum,
                    // record, non-class-or-interface Named, and bare-type-
                    // parameter with a `where T: value` constraint. The
                    // existing check renders a "owned is not admissible on
                    // field `f` of type …" diagnostic citing §28.1.
                    checkOwnedDeclType(
                        rt, fd->span.begin,
                        std::string("field `") + std::string(fd->name) + "`");
                }
            }
        }
        // Issue #163: resolve types embedded in the initializer
        // expression (e.g. `new T()`), so a class-typed field
        // initializer is fully typed — mirrors what ctor/method
        // bodies get via resolveTypesInBody below.
        if (fd->initializer) resolveTypesInExpr(*fd->initializer, parent);
    } else if (auto* md = dynamic_cast<const ast::MethodDecl*>(&m)) {
        // §28.1 (v0.196, #1817): expose this method's own `where T: …` clauses
        // to checkOwnedDeclType (below) so it can reject an `owned` marker on a
        // bare type parameter constrained `where T: value`. Save/restore around
        // the whole branch, mirroring currentOuterType_ — a leaked pointer would
        // misattribute these constraints to a later member.
        const std::vector<ast::GenericConstraint>* savedConstraints =
            currentMethodConstraints_;
        currentMethodConstraints_ = &md->genericConstraints;
        // #2713: expose this method's OWN generic parameters for the same
        // save/restore lifetime, so the owning-element obligation can tell a
        // name bound HERE from one bound by the enclosing type it shadows.
        const std::vector<ast::GenericParam>* savedMethodParams =
            currentMethodGenericParams_;
        currentMethodGenericParams_ = &md->genericParams;
        // §14.6 (v0.262, #3271): expose this method's DECLARATION on the same
        // lifetime, so a self-naming generic call in the body below can be
        // attributed to this generic member's own node.
        const ast::MethodDecl* savedMethodDecl = currentMethodDecl_;
        currentMethodDecl_ = md;
        Scope methodScope;
        methodScope.parent = parent;
        // fix #6934 (§14.1 "Type-parameter names", §21.10, v0.340): classify
        // the method's IMMEDIATE enclosing type for the reuse check below.
        //  - A direct member of a LOCAL type: §14.1 exempts "at a method of a
        //    local type, an enclosing method's or type's [type parameter],
        //    which is not in scope in a local type's declaration (§21.10's
        //    no-reference restriction)". A local type declares no type
        //    parameters of its own (§21.10 Restrictions (v1)), so only the
        //    own-list duplicate check applies. The local-type walk in
        //    resolveTypesInStmt pushes (its body scope, its LocalType symbol),
        //    so `parent` is that scope exactly when the method is its member.
        //  - A member of a type NESTED in a local type: the walk never sets
        //    currentOuterType_ to that nested type (it stays the type
        //    enclosing the method that declares the local type), so the
        //    enclosing-type check below compares against the wrong type and
        //    the scope walk skips `parent` — the nested type's OWN type
        //    parameters. Check `parent`'s generic-parameter markers first.
        bool directLocalTypeMember = false;
        bool nestedInLocalType = false;
        if (inLocalTypeMembers_) {
            if (!typeBodyScopes_.empty() &&
                typeBodyScopes_.back().first == parent &&
                typeBodyScopes_.back().second &&
                typeBodyScopes_.back().second->isLocalType)
                directLocalTypeMember = true;
            else
                nestedInLocalType = true;
        }
        for (std::size_t i = 0; i < md->genericParams.size(); ++i) {
            const auto& g = md->genericParams[i];
            // §14.1 / §26.4 / App. C.1 (fix #5393, #5227, #5257, #5264;
            // v0.314): the names in one type-parameter list are distinct. A
            // generic method's type parameter may not reuse the name of a type
            // parameter in scope at its declaration — its enclosing type's or
            // its generic extension block's.  Check for duplicate within this
            // list first.
            for (std::size_t j = 0; j < i; ++j) {
                if (md->genericParams[j].name == g.name) {
                    ctx_.diagnostics().report(
                        Severity::Error, md->span.begin,
                        "duplicate type parameter name `" +
                            std::string(g.name) +
                            "` in this type-parameter list (§14.1, v0.314)");
                    break;
                }
            }
            // fix #6934: see the classification above the loop.
            if (directLocalTypeMember) {
                methodScope.names[g.name] = nullptr;
                continue;
            }
            if (nestedInLocalType && parent) {
                auto own = parent->names.find(g.name);
                // nullptr is the generic-parameter marker (a nested type's
                // entry is its NestedTypeSymbol*).
                if (own != parent->names.end() && own->second == nullptr) {
                    ctx_.diagnostics().report(
                        Severity::Error, md->span.begin,
                        "type parameter `" + std::string(g.name) +
                            "` reuses the name of a type parameter in "
                            "enclosing scope; rename one of them (§14.1, v0.314)");
                    methodScope.names[g.name] = nullptr;
                    continue;
                }
                // fix #6965 (§11.6 "Nested types of a generic type", §14.1,
                // §21.10, v0.340): the enclosing method's and enclosing
                // types' type parameters are NOT in scope in a type nested
                // in a local type, so a method of it may reuse their names.
                methodScope.names[g.name] = nullptr;
                continue;
            }
            // fix #6965 (§11.6, v0.340): "Because the name is not in scope, a
            // nested type, or a method of one, may declare a type parameter
            // spelled like an enclosing type's (§14.1)." The type's OWN
            // parameters are checked just below via currentOuterType_; the
            // scope walk after it would reach the ENCLOSING types' scopes,
            // which §11.6 puts out of scope. A nested type's symbol carries a
            // non-empty enclosingTypePath.
            const bool methodOfNestedType =
                currentOuterType_ && !currentOuterType_->enclosingTypePath.empty();
            // Check against enclosing type's generic params (currentOuterType_ is
            // set when inside a type; null for extensions at module scope).
            if (currentOuterType_) {
                for (const Symbol* gp : currentOuterType_->genericParams) {
                    if (gp && gp->name == g.name) {
                        ctx_.diagnostics().report(
                            Severity::Error, md->span.begin,
                            "type parameter `" + std::string(g.name) +
                                "` reuses the name of a type parameter of "
                                "enclosing type `" +
                                std::string(currentOuterType_->name) +
                                "`; rename one of them (§14.1, v0.314)");
                        break;
                    }
                }
            }
            // Also check parent scope's names: for extension methods the extension
            // head's params live there (parent == extScope).  Skip the immediate
            // type's typeScope when currentOuterType_ is set (already checked
            // via currentOuterType_->genericParams) to avoid double-reporting.
            //
            // fix #11313 (§14.1, v0.376): only a TYPE PARAMETER in scope
            // forbids the reuse.  §14.1 says "a generic method's type parameter
            // does not reuse the name of a type parameter in scope at its
            // declaration, including its enclosing type's or its generic
            // extension block's" — a same-named TYPE (a class, a record, an
            // enum, an interface, a type alias) is NOT a type parameter, so it
            // does not forbid the name.  The scope walk compared the NAME
            // alone, so any same-named declaration in an enclosing scope
            // rejected the program: `import System.Serialization;` injects the
            // stdlib §2.15 facades into the unit, and their methods declare a
            // type parameter `T`, so a program that declares its own `class T`
            // was refused with "type parameter `T` reuses the name of a type
            // parameter in enclosing scope" although it declares no type
            // parameter at all.
            //
            // §2.7 rule 1 (v0.376) puts the type parameter at the link of the
            // declaration that declares it — a method's in LOCAL SCOPE — so the
            // method's own `T` still wins over a same-named module
            // declaration; see ExprTC::lookupName's own comment for the
            // expression position.
            //
            // The scope table's null value is the generic-parameter MARKER
            // (the same sentinel resolveTypeDecl writes for a type's own
            // parameters), so a null value is exactly "a type parameter is in
            // scope here" and a non-null value is a real declaration of the
            // name.
            for (Scope* s = parent; s && !methodOfNestedType; s = s->parent) {
                if (currentOuterType_ && s == parent) continue;
                auto it = s->names.find(g.name);
                if (it != s->names.end() && it->second == nullptr) {
                    ctx_.diagnostics().report(
                        Severity::Error, md->span.begin,
                        "type parameter `" + std::string(g.name) +
                            "` reuses the name of a type parameter in "
                            "enclosing scope; rename one of them (§14.1, v0.314)");
                    break;
                }
            }
            // Register in methodScope only after all checks.
            methodScope.names[g.name] = nullptr;
        }
        for (const auto& p : md->params) {
            if (p.type) resolveType(*p.type, &methodScope);
            // per §28.14 / §22.3 (v0.175): `scoped` only on function-typed params.
            if (p.modifier == "scoped")
                checkScopedIsFunctionTyped(p.type.get(), &methodScope, p.name,
                                           "parameter", md->span.begin);
            // §28.1 "Type requirement" (v0.193): an `owned` / `out owned`
            // parameter's type must be a class, interface, or bare type
            // parameter (move-only value types admitted-redundant). Read the
            // already-cached resolved type — re-resolving would double-report
            // any function-type-slot error the Function case emits.
            //
            // fix #6029 (§28.1 / §12.1 / §8.1, v0.355): `Object` is a CLASS
            // TYPE, and §28.1 admits `owned` on one — "`Object` is such a
            // class type (§8.1) … the marker transfers whatever value the
            // position holds, and a runtime-managed value there … carries no
            // obligation". The old §28.1 check classified `Object` with the
            // primitives and reported "a primitive value type", which is
            // false. Where the parameter belongs to an `override` of one of
            // `Object`'s three virtual members (§8.1), the operative fault is
            // §12.1's parameter-modifier match — the base member declares no
            // modifier — and the §12.1 check reports it (the
            // `checkObjectSlotOverrideSignature` path: "override of
            // `Equals` does not match `Object.Equals`'s parameter
            // modifiers"). So the §28.1 type requirement is NOT applied to
            // that parameter: a second, wrong diagnostic would only bury the
            // right one. §28.1's requirement stays enforced everywhere else
            // (a non-override `owned other: Object?` parameter is still
            // reported there), so this changes no program's verdict.
            if ((p.modifier == "owned" || p.modifier == "out owned") && p.type) {
                const TypeRef* pTy = ctx_.resolvedType(*p.type);
                const bool objectTyped =
                    pTy && pTy->kind == TypeRef::Kind::Primitive &&
                    pTy->primitive == PrimitiveType::Object;
                bool objectSlotOverride = false;
                if (objectTyped &&
                    (md->name == "Equals" || md->name == "GetHashCode" ||
                     md->name == "ToString")) {
                    for (std::string_view mod : md->modifiers)
                        if (mod == "override") { objectSlotOverride = true; break; }
                }
                if (!objectSlotOverride)
                    checkOwnedDeclType(pTy, md->span.begin,
                                       p.modifier == "out owned"
                                           ? "an `out` parameter"
                                           : "a parameter");
            }
            // per §17.11 (#1166): resolve the inner type nodes of a parameter's
            // default-value expression (e.g. the `T` in `:= default(T)`) so the
            // §17.11 defaultIllFormed well-formedness check in ExprTypecheck can
            // run on it — without resolution `resolvedType(de->type)` is null and
            // an ill-formed `default(R)` param default slips through silently.
            if (p.defaultValue) resolveTypesInExpr(*p.defaultValue, &methodScope);
        }
        // per §28.14 (v0.180, #1606): `scoped` on a static method's parameter
        // requires an `owned` return — otherwise no call site can ever resolve
        // a bounding object for the stored value. AST-only check (isStatic /
        // returnOwned are both parsed flags), so it runs before type
        // resolution needs anything further.
        {
            bool isStatic = false;
            for (std::string_view mod : md->modifiers) {
                if (mod == "static") { isStatic = true; break; }
            }
            checkScopedStaticNeedsOwnedReturn(md->params, isStatic,
                                              md->returnOwned, md->name,
                                              md->span.begin);
        }
        if (md->returnType) resolveType(*md->returnType, &methodScope);
        // §28.1 "Type requirement" (v0.193): an `owned` return type must be a
        // class, interface, or bare type parameter (move-only value types
        // admitted-redundant). Uses the cached resolved return type.
        if (md->returnOwned && md->returnType)
            checkOwnedDeclType(ctx_.resolvedType(*md->returnType),
                               md->span.begin, "a return type");
        // §22.4 (v0.183, #1585): validate any out-nullability postcondition
        // against the resolved return/parameter types.
        checkOutNullPostcond(md->params, md->returnType.get(), &methodScope,
                             md->span.begin);
        for (const auto& gc : md->genericConstraints) {
            for (const auto& item : gc.items) {
                if (item.typeArg) resolveType(*item.typeArg, &methodScope);
            }
        }
        // Slice 3d: also resolve type ascriptions inside the method
        // body (LocalDecl `: Type`, foreach iteration type, …) so
        // ExprTypecheck can pick them up to type identifier uses.
        if (md->bodyKind == ast::MethodBodyKind::Block) {
            // §21.10: a method body is a statement block; a local type
            // declared directly in it leaves scope at the body's end.
            resolveTypesInNestedBlock(md->stmts, &methodScope,
                                      md->span.end.offset);
        } else if (md->bodyKind == ast::MethodBodyKind::Expression &&
                   md->exprBody) {
            // Resolve types embedded in an expression body too (e.g.
            // `=> new T()`), mirroring block bodies — otherwise a
            // factory method's `new T()` has no resolved type.
            resolveTypesInExpr(*md->exprBody, &methodScope);
        }
        // §22.16 (v0.203, #2062): resolve type nodes embedded in each contract
        // clause's expression in the method scope — exactly as the body's
        // types are resolved above. Without this, a clause's `new T(...)`'s
        // `ne->type` is never resolved: the PureChecker's NewExpr admission
        // gate (`rt->declaration->kind == Class`, §22.15/§22.16) reads
        // `ctx_.resolvedType(*ne->type)` and gets null in the clause context,
        // silently admitting class construction that the same expression's
        // body-context arm correctly rejects. The clause expr is visited by
        // ExprTypecheck's `runMethodBody` for bool-typing AFTER this pass; it
        // too relies on the embedded type having been pre-resolved here.
        for (const auto& c : md->contractClauses) {
            if (c.expr) resolveTypesInExpr(*c.expr, &methodScope);
        }
        currentMethodConstraints_ = savedConstraints;  // §28.1 (v0.196, #1817)
        currentMethodGenericParams_ = savedMethodParams;  // #2713
        currentMethodDecl_ = savedMethodDecl;  // §14.6 (v0.262, #3271)
    } else if (auto* od =
                   dynamic_cast<const ast::OperatorDecl*>(&m)) {
        // §28.1 (v0.196, #1817): an operator carries no own generic constraints
        // (OperatorDecl has none); its `where T: value` bound comes from the
        // enclosing type (currentOuterType_). Null this out so a prior method's
        // constraints cannot leak into checkOwnedDeclType for the operator
        // return; restore on exit.
        const std::vector<ast::GenericConstraint>* savedConstraints =
            currentMethodConstraints_;
        currentMethodConstraints_ = nullptr;
        // #2713: an operator declares no generic parameters (OperatorDecl has
        // no genericParams list), so null this for the same reason the
        // constraints are nulled — a prior method's parameters must not leak in
        // and mask an enclosing-type name here.
        const std::vector<ast::GenericParam>* savedMethodParams =
            currentMethodGenericParams_;
        currentMethodGenericParams_ = nullptr;
        // §14.6 (v0.262, #3271): an operator is not a generic member, so no
        // self-edge can be attributed here; null the method decl for exactly
        // the reason the parameter list above is nulled.
        const ast::MethodDecl* savedMethodDecl = currentMethodDecl_;
        currentMethodDecl_ = nullptr;
        Scope methodScope;
        methodScope.parent = parent;
        for (const auto& p : od->params) {
            if (p.type) resolveType(*p.type, &methodScope);
            // per §28.14 / §22.3 (v0.175): `scoped` only on function-typed params.
            if (p.modifier == "scoped")
                checkScopedIsFunctionTyped(p.type.get(), &methodScope, p.name,
                                           "parameter", od->span.begin);
            // per §17.11 (#1166): resolve a parameter default's inner types.
            if (p.defaultValue) resolveTypesInExpr(*p.defaultValue, &methodScope);
        }
        if (od->returnType) resolveType(*od->returnType, &methodScope);
        // §28.1 "Type requirement" (v0.193): an operator's `owned` return type
        // (the only owned-admitting position on an operator — §25.2 rejects
        // `owned` on operator parameters) must be a class, interface, or bare
        // type parameter. Uses the cached resolved return type.
        if (od->returnOwned && od->returnType)
            checkOwnedDeclType(ctx_.resolvedType(*od->returnType),
                               od->span.begin, "a return type");
        // §22.4 (v0.183, #1585): the postcondition is a method-only feature —
        // an operator declaration never admits it (returnType passed as null).
        checkOutNullPostcond(od->params, nullptr, &methodScope, od->span.begin);
        if (od->bodyKind == ast::MethodBodyKind::Block) {
            resolveTypesInNestedBlock(od->stmts, &methodScope,
                                      od->span.end.offset);
        } else if (od->bodyKind == ast::MethodBodyKind::Expression &&
                   od->exprBody) {
            resolveTypesInExpr(*od->exprBody, &methodScope);
        }
        currentMethodConstraints_ = savedConstraints;  // §28.1 (v0.196, #1817)
        currentMethodGenericParams_ = savedMethodParams;  // #2713
        currentMethodDecl_ = savedMethodDecl;  // §14.6 (v0.262, #3271)
    } else if (auto* cd =
                   dynamic_cast<const ast::ConstructorDecl*>(&m)) {
        Scope ctorScope;
        ctorScope.parent = parent;
        for (const auto& p : cd->params) {
            if (p.type) resolveType(*p.type, &ctorScope);
            // per §28.14 / §22.3 (v0.175): `scoped` only on function-typed params.
            if (p.modifier == "scoped")
                checkScopedIsFunctionTyped(p.type.get(), &ctorScope, p.name,
                                           "parameter", cd->span.begin);
            // per §17.11 (#1166): resolve a parameter default's inner types.
            if (p.defaultValue) resolveTypesInExpr(*p.defaultValue, &ctorScope);
        }
        // §22.4 (v0.183, #1585): a constructor is not a bool-returning method,
        // so any postcondition on its parameters is rejected (null returnType).
        checkOutNullPostcond(cd->params, nullptr, &ctorScope, cd->span.begin);
        // §21.10: a constructor body is a statement block too.
        resolveTypesInNestedBlock(cd->body, &ctorScope, cd->span.end.offset);
        // §22.16 (v0.203, #2062): resolve type nodes embedded in each contract
        // clause's expression in the constructor scope — mirrors the method-
        // decl handling above. Without this a clause's `new T(...)` has no
        // resolved type and the PureChecker's NewExpr admission gate
        // (`rt->declaration->kind == Class`, §22.15/§22.16) silently admits
        // class construction that the body-context arm correctly rejects.
        for (const auto& c : cd->contractClauses) {
            if (c.expr) resolveTypesInExpr(*c.expr, &ctorScope);
        }
    } else if (auto* dd =
                   dynamic_cast<const ast::DestructorDecl*>(&m)) {
        resolveTypesInNestedBlock(dd->body, parent, dd->span.end.offset);
    } else if (auto* pd =
                   dynamic_cast<const ast::PropertyDecl*>(&m)) {
        if (pd->type) resolveType(*pd->type, parent);
        for (const auto& p : pd->indexerParams) {
            if (p.type) resolveType(*p.type, parent);
            // per §17.11 (#1166): resolve an indexer parameter default's types.
            if (p.defaultValue) resolveTypesInExpr(*p.defaultValue, parent);
        }
        // §22.4 (v0.183, #1585): an indexer is not a bool-returning method; a
        // postcondition on an indexer parameter is rejected (null returnType).
        checkOutNullPostcond(pd->indexerParams, nullptr, parent, pd->span.begin);
        // §23.2/§23.3 (FINDING [4]): resolve types embedded in accessor
        // bodies — `new T()`, LocalDecl `: Type`, etc. — exactly as method
        // bodies are resolved above (line 283). Without this a getter/setter
        // body's `new Exception(...)` (the §23.3 throwing-setter idiom) has no
        // resolved type, so it is typed null and codegen elides the
        // construction, leaving the throw with a null exception value.
        Scope propScope;
        propScope.parent = parent;
        // The expression-body property form (`property P: T => expr;`).
        if (pd->bodyKind == ast::PropertyBodyKind::Expression && pd->exprBody)
            resolveTypesInExpr(*pd->exprBody, &propScope);
        // The auto-property initializer (`property P: T := expr;`).
        if (pd->autoInitializer)
            resolveTypesInExpr(*pd->autoInitializer, &propScope);
        // The block-form property accessors (`get => expr;` / `get => do … end;`).
        for (const auto& acc : pd->accessors) {
            if (acc.bodyKind == ast::PropertyAccessorBodyKind::Expression &&
                acc.exprBody)
                resolveTypesInExpr(*acc.exprBody, &propScope);
            else if (acc.bodyKind == ast::PropertyAccessorBodyKind::Block)
                // §21.10: an accessor body is a statement block.
                resolveTypesInNestedBlock(acc.stmts, &propScope,
                                          pd->span.end.offset);
        }
    } else if (auto* ed = dynamic_cast<const ast::EventDecl*>(&m)) {
        if (ed->type) resolveType(*ed->type, parent);
    } else if (auto* cd2 = dynamic_cast<const ast::ConstDecl*>(&m)) {
        if (cd2->type) resolveType(*cd2->type, parent);
    } else if (auto* nt =
                   dynamic_cast<const ast::NestedTypeMember*>(&m)) {
        if (nt->decl) resolveTypeDecl(*nt->decl, parent);
    }
}

Symbol* Resolver::lookupName(std::string_view name, Scope* scope) {
    for (Scope* s = scope; s; s = s->parent) {
        auto it = s->names.find(name);
        if (it != s->names.end()) return it->second;
    }
    return nullptr;
}

// fix #6383 follow-up (§2.7, warning row, v0.338): does `m` DECLARE its own
// name as its declared type — §2.7's `property Color: Color` and
// `property Buffer: Buffer<int>` idioms?
//
// §2.7's warning row is explicit that these two are a CARVE-OUT: "warn,
// unless the member's declared type is the resolved type (or an instantiation
// of the resolved generic) — the `property Color: Color` idiom; qualify `this.`
// to reach the member", and the prose repeats it ("the `property Color: Color`
// and `property Buffer: Buffer<int>` idioms are its carve-out"). The carve-out
// is stated where §2.7 states the member-vs-type contest generally, so it
// governs the stop rule too: a member that spells the colliding name in its own
// declared type is not a blocker.
//
// It has to be a carve-out, not a coincidence. A stop that read such a member
// as a blocker would make the member UN-DECLARABLE — `property Color: Color`
// would stop its own type's resolution. MEASURED: without this, a nested
// `record Inner`'s `constructor(c: Color)` inside a `record Outer` declaring
// `public property Color: Color` is rejected, where on the base it resolves to
// the module-level `choice Color`. The same idiom in a TOP-LEVEL record is the
// pinned accept `tests/codegen/choice_body_record_ctor_store_2097_test.cpp`
// `spec_2_7_dotted_head_member_typed_as_colliding_type_accepted`.
//
// The test is SPELLING, not resolved-type identity, and is a conservative
// approximation of §2.7's "the member's declared type is the resolved type":
// it asks whether the declared type's HEAD is the colliding name, which is
// what makes the idiom spellable at all. The direction it can err in is the
// one that accepts rather than rejects — a declared type of `Color.Something`
// under a colliding name `Color` also unblocks — and there the name resolves to
// the very `Color` the declared type's head names, which is what the spelling
// asked for.
//
// ⚠ BOTH SOURCES (#4539) — and that is what each `SEAM-ACCESSOR` below is
// claiming, so it has to be true of the whole predicate rather than of the
// ladder alone. `check_imported_symbol_reads.py` CLASS 3 counts a
// `dynamic_cast` on `Symbol::decl` because `ModuleLoader` leaves that null for
// an IMPORTED member: the spelling-only form answered the substantive question
// "is the colliding name this member's own declared type?" with a silent "no"
// across a module boundary, which is exactly the wrong-but-quiet shape that
// family exists to catch. So the declared type is resolved through the AST when
// there is one and through the loader's OWN side tables when there is not —
// `SemaContext::importedMemberType` / `importedReturnType`, the same two tables
// `storageComponentType` and the §28.5 owning-element walk consult.
//
// WHY NOT ROUTE THROUGH AN EXISTING SANCTIONED ACCESSOR — this is the reason
// each `SEAM-ACCESSOR` below carries, not only the marker. Four are available
// (`storageComponentType`, `methodReturnResolvedType`, `eventPayloadResolvedType`,
// `formalParamResolvedType`) and all four were rejected, on ONE ground.
// (a) COVERAGE, and it is independently sufficient: `storageComponentType`
// covers a `FieldSymbol` and a
// `PropertySymbol` and returns null for every other member kind, so routing the
// carve-out through it would narrow the predicate from six member kinds to two
// and flip cases §2.7's warning row admits — a behaviour change smuggled in as a
// plumbing fix, and row 10
// (`spec_2_7_property_color_color_carve_out_in_a_top_level_body`) — and its
// nested twin, row 9 — ARE that `property Color: Color` carve-out. The three
// return/payload accessors do not cover fields, properties or consts at all.
//
// The former second reason, (b) "THE RESOLVED-TYPE TRAP", is WITHDRAWN. It
// claimed the four accessors answer the RESOLVED type where `headName()` answers
// the declared SPELLING, so routing through one would compare a different head
// and silently flip the carve-out. Neither half survives contact with the code:
//   * `headName()` is not a spelling reader. It returns `aliasResolvedHead`
//     FIRST (`TypeRef.hpp:80-81`, the member at `:72`), and the alias-resolution
//     path FILLS that field with the UNDERLYING head — for a concrete aliased
//     type, `ref.aliasResolvedHead = underlying->headName()` at the bottom of
//     this file — so `property Color: Alias` under `type Alias := Color` yields
//     the head `Color`, i.e. the RESOLVED head. That is precisely what §2.7's
//     warning row asks for: "warn, unless the member's declared type IS the
//     resolved type …" (`Bezel_Language_Spec.md:209`). The old text here cited
//     a line of a `TypeRef` translation unit that DOES NOT EXIST — `git ls-files`
//     carries only `src/sema/TypeRef.hpp`, never a `.cpp` beside it — so its
//     "1462" named nothing; the field it meant is at `TypeRef.hpp:72` and the
//     preference is the first line of `headName()` at `TypeRef.hpp:81`.
//   * Nor does an accessor change what the compare reads. Each hands back a
//     `const TypeRef*` (the event one through an out-parameter), which this
//     predicate would then read with the SAME `headName()` call the AST arm
//     below already uses. A resolved-type route is not an alternative reading
//     of this question; it is the same reading with a narrower KIND filter.
//
// (b) also mis-cited its row: it called row 11
// (`spec_2_7_top_level_own_member_does_not_end_a_bare_type_search`) the
// `property Color: Color` carve-out, which is rows 9/10 per this file's test
// header — row 11 is the top-level residual, and the same sentence used "row
// 11" a second time for the guard, in an incompatible sense.
//
// ⚠ A DIVERGENT TWIN OF THIS PREDICATE WILL EXIST IN ONE BINARY AFTER
// COMPOSITION, AND THAT IS RECORDED HERE SO IT IS NOT DISCOVERED LATE.
// `src/sema/TypeResolution_Checks.cpp` carries a second, 2-argument
// `static memberDeclaresCollidingName` in `enclosingMemberBareName` (sibling
// branch `1032140a`, `r31-p-couple`), AST-only and still reading the raw
// `ty->name->parts.front()` rather than `headName()`. Once both land, §2.7's
// carve-out is answered two different ways in one binary, and neither is
// authoritative until they are unified. The Checks.cpp half must delete its
// copy and share this one — or reach the same head read independently.
//
// ⚠ AND THAT HALF CANNOT LAND ON A MARKER ALONE. Its single
// `// SEAM-ACCESSOR:` sits directly ABOVE THE FUNCTION SIGNATURE, and the
// checker's `exempt_lines()` walks forward from a marker, skipping blanks and
// `//` continuations, and BREAKS ON THE FIRST CODE LINE. The window therefore
// exempts the marker and its comment continuations and the signature, and
// covers NONE of the six `m->decl` reads at the cast arms below it — so with
// that half alone `--strict` stays at exit 1 and the pair stays unpickable.
// (QUOTED from the review's own reading of `exempt_lines()` in that tree;
// this file's six markers are INSIDE the body, each immediately above the read
// it exempts, which is the structural difference.) The fix for that lane is to
// DELETE the inert marker and replace it with SIX effective ones, one per read;
// a marker that exempts the signature instead of the reads changes no count.
//
// ⚠ THE IMPORTED FALLBACK IS CURRENTLY UNREACHABLE, and that is MEASURED on
// this file rather than assumed. `enclosingTypeMemberBlocksBareName` — this
// predicate's only caller (itself called once, from the `typeBodyScopes_` walk
// at the end of `lookupBareTypeName`) — reaches members only through
// `Resolver::typeBodyScopes_`, whose push sites are BOTH in this file and BOTH
// driven by the local AST: `resolveTypeDecl` (line 1425; the matching pop is
// line 1830), which has exactly two call sites of its own (line 1164's module
// walk, and line 2258's §11.3 nested-type loop, which is itself inside that
// walk), and — since fix #6401 — `resolveNamed`'s §21.10 arm, which pairs a
// LOCAL type's body scope with the `TypeSymbol` `collectTypeDecl` just built
// for it (the matching pop is in the same arm). `ModuleLoader` never calls
// either: it populates `importedByModule_` and reconstructs an imported
// type's `enclosingTypePath` directly (ModuleLoader.cpp:799 —
// `t->enclosingTypePath = parent.arityEnclosingPath();` — and the
// `registerNestedTypeShells` twin at `:6220`), so
// an imported type never acquires a `typeBodyScopes_` entry and never reaches
// this predicate. Every member consulted here is therefore locally collected
// and carries a `decl`.
//
// ⚠ THAT PREMISE HAS NOTHING GUARDING IT. There is no invariant check, no
// assertion and no test behind the two push sites: a `typeBodyScopes_`
// push reachable for a reconstructed/imported type, or a
// `ModuleLoader`-side `resolveTypeDecl` call, would make the fallback reachable
// and this comment's reachability claim false with nothing turning red. It is
// stated here rather than assumed precisely because this commit is the one
// adding the fallback those sites would be exercising. That is also the
// reason this predicate is deliberately NOT registered in
// `check_seam_accessor_conformance.py`: a registered accessor owes a
// `tests/module/` cross-module row, and with the reachability above no
// reachable program could discharge it.
static bool memberDeclaresCollidingName(const Symbol* m, std::string_view name,
                                        const SemaContext& ctx,
                                        const ast::Type* resolving) {
    if (!m) return false;
    const ast::Type* ty = nullptr;
    if (m->decl) {
        // SEAM-ACCESSOR: the both-sources arm — a member's DECLARED type read
        // off the local AST, with the imported-side tables at the end of this
        // predicate as the second source (#4539). Exempting this read is only
        // truthful because that second source exists; see the note above.
        if (const auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
            ty = pd->type.get();
        // SEAM-ACCESSOR: ditto — FieldDecl arm of the same both-sources read.
        else if (const auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
            ty = fd->type.get();
        // SEAM-ACCESSOR: ditto — MethodDecl arm; a return type is a declared type.
        else if (const auto* md = dynamic_cast<const ast::MethodDecl*>(m->decl))
            ty = md->returnType.get();
        // SEAM-ACCESSOR: ditto — OperatorDecl arm.
        else if (const auto* od = dynamic_cast<const ast::OperatorDecl*>(m->decl))
            ty = od->returnType.get();
        // SEAM-ACCESSOR: ditto — EventDecl arm.
        else if (const auto* ed = dynamic_cast<const ast::EventDecl*>(m->decl))
            ty = ed->type.get();
        // SEAM-ACCESSOR: ditto — ConstDecl arm.
        else if (const auto* cd = dynamic_cast<const ast::ConstDecl*>(m->decl))
            ty = cd->type.get();
    }
    // fix #6410 (§2.7 "Through nesting", warning row, v0.338): the carve-out
    // read BELOW answers "is this member's declared type the resolved type?",
    // but `resolveType` publishes its `TypeRef` with `ctx_.setResolvedType`
    // only AFTER `resolveNamed` has returned — and `resolveNamed` is what
    // performs this lookup. So while the type being resolved IS a member's own
    // declared type, `ctx.resolvedType(*ty)` is null and the carve-out cannot
    // fire at all: `property Color: Color` inside a NESTED (§11.6) or LOCAL
    // (§21.10) type blocks its own declaration and the type position is
    // rejected, while the identical TOP-LEVEL declaration compiles — the stop
    // is off there, not the carve-out working.
    //
    // The node-identity test below is ORDER-INDEPENDENT and needs no resolved
    // type at all. It is exactly the same question: `m->name == name` is
    // already established by the caller's filter, and `ty == resolving` says
    // the member's declared type node IS the node whose head is `name`, which
    // is what `dt->headName() == name` would report once resolution finishes.
    // So this arm cannot answer for a member that does not declare its own
    // name, and cannot answer differently from the resolved read for one that
    // does — it only makes the answer available in the window where the
    // resolved read is empty.
    //
    // §2.7, warning row, in its own words: "warn, unless the member's declared
    // type is the resolved type (or an instantiation of the resolved generic) —
    // the `property Color: Color` idiom; qualify `this.` to reach the member."
    // The prose repeats it ("the `property Color: Color` and `property
    // Buffer: Buffer<int>` idioms are its carve-out"), so a `property Buffer:
    // Buffer<int>` is admitted here too: the node-identity test is on the NODE,
    // and `dt->headName()` on the resolved read is on the HEAD, so the generic
    // instantiation form needs no separate arm.
    //
    // MEASURED (bezelc in this lane worktree at 863d6c6b), the module-level
    // `record Bad<T>(V: T)` twin accepted and the §11.6 nested
    // `public record Wrap public property Bad: Bad<int>? := null;` was REJECTED
    // with "unresolved type name `Bad`; `Bad` is a member of the enclosing type
    // `Wrap`" — the §2.7 stop naming the very member whose declared type is
    // being resolved. The §21.10 LOCAL twin (`property Box: Box` in a local
    // `record Inner`) was rejected the same way (#6424).
    if (ty && ty == resolving) return true;
    const TypeRef* dt = ty ? ctx.resolvedType(*ty) : nullptr;
    // The imported side, keyed by the member symbol rather than by an ast::Type
    // node (there is none) — see the both-sources note above.
    if (!dt) dt = ctx.importedMemberType(m);
    if (!dt) dt = ctx.importedReturnType(m);
    if (!dt) return false;
    // `TypeRef::headName` is the ONE sanctioned reader for a Named TypeRef's
    // head (#1462): the use-site head when there is an AST, the metadata
    // `importedName` when there is not. Reading the raw `astNode->name` here
    // instead — which is what this predicate did — is the same wrong-but-quiet
    // shape one level down, and it is the only reader that would answer the
    // carve-out differently across a module boundary.
    return dt->headName() == name;
}

// fix #6383 follow-up (§2.7 "Through nesting", v0.338): does `owning` declare
// an ACCESSIBLE member called `name` that is NOT a nested type — i.e. does the
// bare-name search stop at `owning` without a type to hand back?
//
// §2.7's stop rule is about the NAME, not about a type of that name: "Ending
// the search at the first type that HAS THE NAME, even when the member cannot
// be used there". So a method, property, field, event or const of that name
// stops the search exactly as a nested type does — there is simply nothing a
// TYPE position can use at the end of it.
//
// A NESTED TYPE does not block: §2.7 says "Nested types of an enclosing type,
// generic or not, are reached by bare name, since a nested type is one type and
// needs no instantiation", and that name is already registered in this type's
// own body scope (`resolveTypeDecl`'s §11.3/#482 loop), so `lookupName` finds
// it in this very scope and never asks.
//
// Accessibility (§2.7 "an ACCESSIBLE member"), under §13's levels: inside the
// OWNING type's own body every level is reachable, so nothing is filtered
// there. For an OUTER enclosing type, `private` (§13.1 — reachable only
// within the declaring type) and `protected` (§13.1 — reachable only within
// the declaring type and types deriving from it; a nested type is not one) are
// not accessible from this body and must not stop the search. `internal`
// (§13.4) is access within the declaring module, which is the only module the
// enclosing chain can come from.
//
// ⚠ THE LAST SENTENCE IS NOT THE WHOLE STORY SINCE fix #6401 (§21.10, v0.338),
// and reading it as the whole story is what this paragraph used to say. §21.10
// states the rule for a body-local type in its own words — "Accessibility there
// is that of the body declaring the local type, so the `private` members of
// the type declaring it count as accessible" — so in the §21.10 chain the
// DECLARING type is an outer link that still ends the search, `private` and
// `protected` included, via `privateVisibleViaDeclaringBody`. Read
// `privateVisibleViaDeclaringBody` beside this paragraph; the §13.1 filter
// itself is unchanged and still governs every other chain.
bool Resolver::enclosingTypeMemberBlocksBareName(
    const TypeSymbol* owning, std::string_view name,
    const ast::Type* resolving) {
    if (!owning) return false;
    // fix #6401 (§21.10 "Local type declarations" + §2.7 "Through nesting",
    // v0.338): a §21.10 LOCAL type's body is a Through-nesting body, and the
    // local type is its OWN innermost link — so the guard below (which turns
    // the whole stop off for a body that is not a nested type's) must not
    // apply, and `ownBody` must be decided by "is this link the local type?"
    // rather than by "is this link `currentOuterType_`?".
    //
    // §21.10 says so in its own words, and it is the reason this is a
    // silent-acceptance fix rather than a widening: "Inside the local type's
    // OWN MEMBER BODIES, a bare name reaches the static members and nested
    // types of the type whose body declares it, and of that type's enclosing
    // types, by §2.7's Through nesting." §2.7's own scope sentence is "IN A
    // NESTED TYPE'S BODIES (§11.6), the enclosing-type lookup visits the
    // nested type and then each type enclosing it, innermost first"; §21.10
    // extends that chain to a body-local type, so the chain a local type's
    // members see is Inner, then the type whose body declares it, then that
    // type's enclosing types.
    //
    // `inLocalTypeMembers_` is the existing, already save/restored flag that
    // marks exactly this window (`resolveNamed`'s §21.10 arm wraps the local
    // type's positional fields, generic constraints and members in it, and
    // restores it on the way out — including for a local type declared inside
    // another local type's method). It is read here rather than a new field
    // so this change touches no header. `owning->isLocalType` is the link
    // test: `ownBody` asks "is this link the body being resolved?", and inside
    // the local type's OWN members that is the local type and never the type
    // whose body declares it — `currentOuterType_` is the DECLARING type at
    // that point, because a local type never opens a `resolveTypeDecl`.
    //
    // ⚠ AND THE DECLARING TYPE'S `private` MEMBERS STILL END THE SEARCH. §2.7
    // (v0.338), local-type sentence, in its own words: "Accessibility there is
    // that of the body declaring the local type, so the `private` members of
    // the type declaring it count as accessible." So the declaring type is NOT
    // own-body here (`ownBody` stays false for it — the body being resolved is
    // the local type's, not the declaring type's), and yet its `private`
    // members are visible at this site, so `privateVisibleViaDeclaringBody`
    // below keeps them out of the §13.1 reachability filter. Reading that
    // filter as governing here instead is what turns this shape into a SILENT
    // ACCEPTANCE: with the declaring type's `private` member filtered away,
    // `lookupBareTypeName` walks past it, reaches a same-named module
    // declaration, and binds that — the outcome §2.7's harm sentence names by
    // name ("keeps a bare name from passing over an enclosing member and
    // silently resolving to a same-named module declaration or import").
    // MEASURED, `private` and `protected` twins, a `private`/`protected
    // method Box` on a nested declaring type `Mid`, a local `record Inner` in
    // `Mid`'s body with `Get(): Box`, and a module-level `record Box(V: int)`:
    // with `privateVisibleViaDeclaringBody` REJECTED naming `Mid` (measured
    // here, both twins, and again as the base's own outcome); WITHOUT it a clean
    // compile that silently binds the module-level `Box` (QUOTED from review,
    // which built the program rather than reading it — the base itself does NOT
    // show this, so do not re-derive it from the base).
    //
    // §2.7 "Through nesting" is otherwise scoped to a NESTED type's bodies —
    // see the scope note above the caller. A top-level type's own body is
    // rule 1 alone, whose table has no type-position row.
    //
    // ⚠ THIS GUARD IS LOAD-BEARING FOR FOUR PINNED ROWS, NOT TWO. An earlier
    // record of this commit under-reported it as two; the reviewer re-ran the
    // delete-the-guard experiment (real rebuild) and got FOUR red
    // (QUOTED from that review, NOT re-derived here):
    //   spec_2_7_dotted_head_member_typed_as_colliding_type_accepted
    //     0p/1f  (tests/codegen/choice_body_record_ctor_store_2097_test.cpp:215)
    //   spec_2_7_top_level_own_member_does_not_end_a_bare_type_search
    //     0p/1f  (tests/sema/enclosing_member_bare_type_name_test.cpp:159)
    //   spec_2_7_property_color_color_carve_out_in_a_top_level_body  0p/1f
    //   spec_2_7_property_color_color_carve_out_in_a_nested_body     0p/1f
    // The last two ARE the `property Color: Color` carve-out rows (9/10 in that
    // header), which the reviewer's reading had predicted would be immune to
    // the guard — the measurement refutes that: the GUARD, not the carve-out,
    // is what holds them up. That materially weakens the withdrawn reason (b)
    // above, and it is why the guard must not move before #6390 is ruled.
    bool ownBody;
    // Whether this link's `private`/`protected` members are visible at the site
    // being resolved for a reason OTHER than being its own body. §2.7
    // (v0.338): inside a local type's bodies "accessibility … is that of the
    // body declaring the local type, so the `private` members of the type
    // declaring it count as accessible" — so the DECLARING type's `private`
    // members end the search even though the body being resolved is the local
    // type's. False everywhere else, where §13.1's reachability governs.
    bool privateVisibleViaDeclaringBody = false;
    if (inLocalTypeMembers_) {
        // fix #6401: a local type's body IS a Through-nesting body, so the
        // guard does not apply here and every link of the chain is consulted.
        // The innermost link is the LOCAL TYPE, which is the body being
        // resolved; `currentOuterType_` is the declaring type here (a local
        // type never opens a `resolveTypeDecl`), so it is NOT own-body.
        ownBody = owning->isLocalType;
        privateVisibleViaDeclaringBody =
            currentOuterType_ != nullptr && owning == currentOuterType_;
    } else {
        if (!currentOuterType_ || currentOuterType_->enclosingTypePath.empty())
            return false;
        ownBody = owning == currentOuterType_;
    }
    for (const Symbol* m : owning->members) {
        if (!m || m->name != name) continue;
        // A nested type is admitted by bare name (§2.7 "Through nesting").
        if (dynamic_cast<const NestedTypeSymbol*>(m)) continue;
        if (memberDeclaresCollidingName(m, name, ctx_, resolving))
            continue;  // §2.7 carve-out
        const auto* member = dynamic_cast<const MemberSymbol*>(m);
        if (member && !ownBody && !privateVisibleViaDeclaringBody &&
            (member->visibility == ast::Visibility::Private ||
             member->visibility == ast::Visibility::Protected))
            continue;
        return true;
    }
    return false;
}

// fix #6383 follow-up (§2.7 "Through nesting", v0.338) — the §2.7 rule
// `lookupName` structurally cannot express.
//
// §2.7, "Through nesting": "In a nested type's bodies, the enclosing-type
// lookup visits the nested type and then each type enclosing it, innermost
// first, at the rank the table gives its members; THE FIRST TYPE THAT HAS AN
// ACCESSIBLE MEMBER OF THAT NAME ENDS THE SEARCH. … Ending the search at the
// first type that HAS THE NAME, even when the member CANNOT BE USED THERE,
// keeps a bare name from passing over an enclosing member and silently
// resolving to a same-named module declaration or import."
//
// The scope chain IS that chain — `resolveTypeDecl` registers a nested type's
// body scope with the ENCLOSING type's body scope as its parent — but a body
// scope registers only the type's GENERIC PARAMETERS and NESTED TYPES
// (`resolveTypeDecl`'s §11.3/#482 loop). A field, method, property, event or
// const is never in it, so `lookupName` walks straight over an enclosing
// member of the name and reaches the module declaration further out.
//
// MEASURED on base c5930d59 (bezelc built in this worktree):
//   module R;
//   public interface Box<in X> method Put(x: X); end Box;
//   public class Holder
//     public method Box(): int return 1; end Box;
//     public method M(): Box<int> return null; end M;
//   end Holder;
// compiled and bound `Box<int>` to the top-level `Box` — while deleting the
// `method Box` gives `unresolved type name `Box``. Same shape with a
// `readonly property Box: int`.
//
// The walk below pairs each body scope with its owning TypeSymbol
// (`typeBodyScopes_`), which is what separates "this scope carried the name"
// from "the type whose body this scope belongs to DECLARES a member of that
// name". The latter ends the search and yields no type; `stoppedAt` reports
// which type, so the caller can name §2.7.
//
// SCOPE OF THE STOP, and it is narrow on purpose. §2.7's paragraph stating the
// stop rule opens "**Through nesting.** IN A NESTED TYPE'S BODIES (§11.6), the
// enclosing-type lookup visits the nested type and then each type enclosing it"
// — the sentence quoted above is scoped to a nested type's bodies, and carries
// its host paragraph's scope with it.
//
// Outside that scope, a TOP-LEVEL type's own body is rule 1 alone, and rule 1's
// normative table has NO row for a type position: its rows are a chain head, a
// bare value read, an assignment target, a bare callee, a head continued by
// `?.`/`!`, and the warning row. Every one is a position at which a NAME is
// read; §2.7 never places the enclosing type's members in a bare TYPE-name
// lookup, so there is no rank for them to occupy and nothing to end the search.
//
// That is not a loophole — it is what makes §2.7's own `property Color: Color`
// idiom spellable, and a test pins it (MEASURED, `tests/codegen/
// choice_body_record_ctor_store_2097_test.cpp`,
// `spec_2_7_dotted_head_member_typed_as_colliding_type_accepted`): in a
// top-level `record Wrap`, `public property Color: Color;` and
// `public constructor(c: Color)` name a module-level `choice Color`, and §2.7's
// warning row names that idiom as a CARVE-OUT — "warn, unless the member's
// declared type is the resolved type … the `property Color: Color` idiom".
// A stop that read a property's own declared type as a blocker would make that
// member un-declarable. So the stop fires in a NESTED type's body and nowhere
// else; a top-level type's own member of the name does not stop the search.
//
// One further axis is NOT covered by the STOP, declared rather than assumed:
//   * BASE types. §2.7's rule-1 ranking paragraph says "the enclosing type's
//     accessible members (inherited included)", but §2.7's "Through nesting"
//     paragraph — the one stating the stop rule quoted above — enumerates the
//     chain as "the nested type and then each type enclosing it", with no base
//     types in it, and inheritance is a separate axis with its own accessor
//     (`baseTypes`). Widening the STOP to base types is a strictly larger
//     change with a much larger blast radius, and is filed separately rather
//     than smuggled in.
//
// fix #7012 (v0.340) covers the OTHER half of that axis, and the two are
// different questions. The stop asks whether an enclosing type ends the search
// WITHOUT a type to hand back; §2.7's normative table answers that a
// same-named member of any other kind, "on the type's own body or on a type
// enclosing it, DECLARED OR INHERITED", NEITHER BINDS NOR ENDS THE SEARCH at a
// bare type name — so a base's same-named method, field or property is still
// not a blocker here, and the deferral above stands unchanged. What #7012 adds
// is the arm that finds a type to RETURN: a base's NESTED TYPE of the name,
// which that same row admits as "the innermost answer". The qualified spelling
// (`K.N` through the derived type) is a third question again — §11.6 gives a
// nested type its DECLARING path (`Outer.Nested`) and §2.8.3 rule 3 identifies
// a type by its declaring qualified name, so it is not claimed here either way.
//
// fix #6401 (§21.10 + §2.7 "Through nesting", v0.338): a §21.10 LOCAL type is
// now a LINK of that chain. `resolveNamed`'s §21.10 arm pairs the local type's
// body scope with its TypeSymbol exactly as `resolveTypeDecl` does, and
// `enclosingTypeMemberBlocksBareName` reads the innermost link off
// `inLocalTypeMembers_` + `isLocalType` rather than off `currentOuterType_`.
// Two things follow that the nested-type path alone did not give, and both are
// rows in `tests/sema/enclosing_member_bare_type_name_test.cpp`:
//   * the LOCAL TYPE's own accessible member ends the search (§2.7's stop
//     sentence names the first type that HAS the name, and the local type is
//     the first link of the chain a body-local type's members see); and
//   * the DECLARING type stays a link that ends the search, `private` and
//     `protected` members included — §2.7 (v0.338), local-type sentence:
//     "Accessibility there is that of the body declaring the local type, so
//     the `private` members of the type declaring it count as accessible."
//     That is the BASE's outcome for this link, arrived at without calling the
//     declaring type own-body: the local type is the body being resolved, and
//     `privateVisibleViaDeclaringBody` is what keeps the declaring type's
//     `private` members out of the §13.1 reachability filter.
//
// §21.10: "Inside the local type's own member bodies, a bare name reaches the
// static members and nested types of the type whose body declares it, and of
// that type's enclosing types, by §2.7's Through nesting."
//
// The stop is placed so it can only ADD a rejection, never remove one: the
// symbol `lookupName` would have returned is returned unchanged, and
// `*stoppedAt` is a separate answer the caller decides about.
//
// fix #7012 (§2.7, v0.340) adds the ONE thing this walk was still missing and
// that its own scope note below declined to guess at: a BASE type's nested
// type. The note is right that widening the STOP to base types is a different
// and larger change — this is not that. The stop answers "does an enclosing
// type end the search without a type to hand back"; the arm added here answers
// "is there a type to hand back", and it only ever admits a NESTED TYPE of the
// name, which is precisely what §2.7's normative table says a bare type name
// may bind to. A base's same-named member of any OTHER kind is untouched: it
// still neither binds nor ends the search, per that row.
//
// §2.7, "Enclosing-type members": "Inside a type's bodies, the enclosing
// type's accessible members (INHERITED INCLUDED; instance and static, ...)
// participate in rule 1's bare-name lookup at a position fixed by the name's
// syntactic shape, decided before any lookup." The table's Bare type name row
// is that position, and states the answer in both halves: the enclosing type's
// members rank "between local scope and module declarations, NESTED TYPES ONLY"
// and "a nested type of the name, DECLARED OR INHERITED, is the innermost
// answer (§2.2 selecting by arity)".
//
// §11.6 names the generic case outright, and it is the one this arm could not
// have reached by extending a lexical chain: a type nested in a generic type "is
// named only where §2.7's enclosing-type lookup reaches it, or reaches a
// non-generic type enclosing it below the generic one (`Node<int>` in `Tree`'s
// own declaration OR IN THE BODY OF A TYPE DERIVING FROM `Tree`; `Inner.Leaf`
// there for a `Leaf` nested in a non-generic `Inner`)".
//
// WHY THE SCOPE CHAIN CANNOT EXPRESS IT. A body scope registers only the type's
// GENERIC PARAMETERS and NESTED TYPES (`resolveTypeDecl`'s §11.3/#482 loop),
// and `resolveMember` gives a nested type's body scope the OUTER type's body
// scope as its parent — so LEXICAL nesting has always resolved through the
// chain. Inheritance is a separate axis with its own accessor (`baseTypes`), and
// no Scope carries it. MEASURED on the base (5c3e10f7), `class B { public class
// N }` with `class K: B` reporting a bare `N` in `K`'s body: "unresolved type
// name `N`", twice, with a generic base (`B<T>` / `K: B<int>`) and with a
// generic nested type (`B<T>`'s `N<U>` spelled `N<string>`) failing identically.
// The qualified spelling was unaffected — `B.N` from outside resolves (#7012).

// fix #7012 (§13.1, §13.4, §11.6, §12.2, v0.340): is the inherited nested type
// `nts` — declared in `declaring`, reached by walking `link`'s base chain —
// accessible at the site being resolved?
static bool inheritedNestedTypeAccessible(SemaContext& ctx, TypeSymbol* link,
                                          TypeSymbol* declaring,
                                          const NestedTypeSymbol* nts) {
    switch (nts->visibility) {
        case ast::Visibility::Public:
        case ast::Visibility::None:
            // §13.1: "`public` — Anyone who can see the enclosing context".
            // `None` is not reachable for a nested type: §11.6 requires the
            // visibility keyword ("omitting the keyword is a compile error, not
            // a default"), and §13.3 gives no member kind a default.
            //
            // §11.6's EFFECTIVE-VISIBILITY clamp ("a nested type's effective
            // visibility is the more restrictive of its declared visibility and
            // its enclosing class's visibility") needs no arm here, and the
            // reason is structural rather than assumed: a non-public enclosing
            // type that would clamp a `public` nested type below `public` is
            // itself unreachable from another module, because an `internal`
            // top-level type is not exported at all. MEASURED cross-module, an
            // `internal class Outer` wrapping the declaring class: naming it
            // from the importing module fails with "module `Lib` has no public
            // type `Outer` (§2.7)" before any member of it is considered. The
            // one place the clamp could still bite — same module — is the case
            // where every type involved is visible by §13.1 anyway.
            return true;
        case ast::Visibility::Internal:
            // §13.1: "`internal` — Code in the same module"; §13.4 closes
            // `internal` by compilation, so an imported declaring type or an
            // imported member of it is out of reach in either role.
            return !ctx.isImported(nts) && !ctx.isImported(declaring);
        case ast::Visibility::Protected:
            // §13.1: "`protected` — The declaring class and all classes derived
            // from it". `declaring` is reached ONLY by walking `link`'s own
            // base chain, so `link` is by construction a class derived from
            // `declaring` — the second half of the level, which is why this arm
            // cannot fail. The test is on `link`, the type whose members this
            // rank of the lookup consults (§2.7 "Through nesting" ranks "each
            // type enclosing it ... at the rank the table gives ITS members"),
            // and not on the innermost body being resolved: §2.7's
            // accessibility sentence adds that in a nested type's body "the
            // `private` and `protected` members of every type enclosing the
            // body ... count as accessible", so a `protected` nested type of a
            // base reaches a nested type's body as well as the derived type's
            // own. (MEASURED, the value-position twin does NOT: a `protected
            // static` member of a base is NOT reachable by bare name from a
            // nested type's body — `unresolved identifier `S``. The two
            // positions are separate rules and only this one is claimed.)
            return true;
        case ast::Visibility::Private:
            // §13.1: "`private` — The declaring class only", extended by §11.6
            // "in both directions" between a class and the types nested in it
            // "at any depth", and by §12.2's carve-out — "a derived class
            // nested inside the base class (§11.6) sees the base's `private`
            // members and is blocked by them". `link` is strictly a DERIVED
            // class here, never `declaring` itself, so the two nesting tests
            // are the whole of what is left.
            return isNestedWithin(link, declaring) ||
                   isNestedWithin(declaring, link);
    }
    return true;
}

// fix #7012 (§2.7 "Through nesting" + §2.2 arity, v0.340): the nearest type,
// breadth-first through `link`'s base chain, that carries a nested type of
// `name` whose arity the reference fixes and that is accessible at the site.
//
// fix #7084 (§2.2, v0.343): `arityMismatch` is the out-parameter that keeps
// the FIRST accessible candidate whose arity the reference does NOT fix. Such
// a candidate is not the one §2.2's arity rule SELECTS, but it IS one of the
// candidates — "where none has that arity, it resolves to the first of them
// and is Appendix C.1's arity error" — so the caller can resolve to it and
// report the arity error instead of an unresolved name. The parameter is
// in/out: a candidate found at an earlier link is kept.
static NestedTypeSymbol* findInheritedNestedType(SemaContext& ctx,
                                                 TypeSymbol* link,
                                                 std::string_view name,
                                                 std::size_t refArity,
                                                 NestedTypeSymbol** arityMismatch) {
    if (!link) return nullptr;
    // Nearest base first: the order `ExprTC::lookupMember` and this file's
    // `findFieldInTypeChain` both use for an inherited member. Two bases
    // declaring the same nested-type name would be a sibling-base ambiguity,
    // which those two carry as a separate slice too — §12.2 forbids the
    // ordinary shape (a derived type may not reuse the name of an inherited
    // member visible at its declaration site), so the two never meet at a
    // declaration that this arm can reach.
    std::vector<TypeSymbol*> frontier(link->baseTypes.begin(),
                                      link->baseTypes.end());
    // fix #10550 (§12.10, v0.361): the base-type chain this walk follows can
    // CYCLE — two interfaces that inherit from EACH OTHER (`IA<T>: IB<T>` and
    // `IB<T>: IA<T>`) — and §12.10 rejects that chain ("circular inheritance
    // detected at `IA` — base-type chain re-enters this type"). The walk had
    // NO guard, so it followed the cycle without end: the compile never
    // returned (MEASURED: rc=124 at the 40 s cap, NO output — a busy loop,
    // not memory growth) instead of the §12.10 refusal. The `base == link`
    // test only skipped the STARTING type re-entered DIRECTLY, so a cycle of
    // LENGTH > 1 (the mutual shape) was followed forever.
    //
    // The guard is a VISITED SET of declarations. A declaration's nested types
    // do not depend on the instantiation it is reached through, so visiting
    // it once is enough, and the FIRST visit keeps §2.7's order ("nearest
    // base first") — the walk's RESULT is unchanged for every acyclic chain.
    // `link` is seeded, so the walk still skips the starting type re-entered
    // directly, exactly as the `base == link` test did.
    std::unordered_set<TypeSymbol*> seen;
    seen.insert(link);
    for (std::size_t i = 0; i < frontier.size(); ++i) {
        TypeSymbol* base = frontier[i];
        if (!base) continue;
        if (!seen.insert(base).second) continue;
        for (Symbol* m : base->members) {
            auto* nts = dynamic_cast<NestedTypeSymbol*>(m);
            if (!nts || !nts->type || nts->name != name) continue;
            // §13.1 / §13.4: a member that is not accessible at the site is
            // not a candidate at all, so it is not "one of them" either.
            if (!inheritedNestedTypeAccessible(ctx, link, base, nts)) continue;
            // §2.7 "Through nesting": the enclosing-type lookup ends at "the
            // first type that has a NESTED TYPE of the name, declared or
            // inherited, WHOSE ARITY THE REFERENCE FIXES (§2.2)". §2.2: "a
            // reference resolves to the first, in that rule's order, whose
            // arity its type-argument list fixes". So an arity-mismatched
            // candidate is not the one SELECTED: the walk continues to the
            // next base rather than binding it. fix #7084: it is still
            // remembered, because §2.2's fallback — "where none has that
            // arity, it resolves to the first of them and is Appendix C.1's
            // arity error" — resolves to it when NOTHING matches.
            if (nts->type->genericParams.size() != refArity) {
                if (arityMismatch && !*arityMismatch) *arityMismatch = nts;
                continue;
            }
            return nts;
        }
        for (TypeSymbol* b : base->baseTypes) frontier.push_back(b);
    }
    return nullptr;
}

Symbol* Resolver::lookupBareTypeName(std::string_view name, Scope* scope,
                                     TypeSymbol** stoppedAt,
                                     const ast::Type* resolving) {
    if (stoppedAt) *stoppedAt = nullptr;
    // fix #7012 (§2.7 "Through nesting" + §2.2, v0.340): the arity this
    // reference fixes. `resolving` IS the node being resolved — the one call
    // site passes `&t`, the `ast::Type` `resolveNamed` is resolving (the same
    // node §2.7's `property Color: Color` carve-out reads above) — so this
    // reads it off rather than adding a parameter and a header declaration.
    const std::size_t refArity =
        resolving ? resolving->genericArgs.size() : 0;
    // fix #7084 (§2.2, v0.343): the FIRST inherited nested type of the name
    // whose arity the reference does NOT fix. Kept across the walk, because
    // §2.2's fallback resolves to the first of the candidates when NONE of
    // them has the reference's arity.
    NestedTypeSymbol* arityMismatch = nullptr;
    for (Scope* s = scope; s; s = s->parent) {
        // §2.7 rule 1 ranks local scope ABOVE the enclosing type's members, so
        // a name carried by this scope (a local, a parameter, a generic-
        // parameter marker, or a nested type of the enclosing type itself) is
        // the answer and no enclosing type is passed over. Only a scope that
        // carries nothing can end the search below.
        auto it = s->names.find(name);
        if (it != s->names.end()) return it->second;
        // The type whose body this scope IS, if it is a type body scope: §2.7's
        // enclosing-type link, paired with its owner by `typeBodyScopes_` (see
        // that field's declaration for why a scope alone cannot say it).
        TypeSymbol* link = nullptr;
        for (const auto& entry : typeBodyScopes_) {
            if (entry.first == s) {
                link = entry.second;
                break;
            }
        }
        if (!link) continue;
        // The §2.7 stop, unchanged and still ahead of anything added below: it
        // only ever takes a member of a kind a TYPE position cannot use, and it
        // is load-bearing for four pinned rows (named above).
        if (stoppedAt &&
            enclosingTypeMemberBlocksBareName(link, name, resolving)) {
            *stoppedAt = link;
            return nullptr;
        }
        // fix #7012: a base type's nested type, which the chain cannot reach.
        // Placed after the stop so the stop keeps its exact precedence, and
        // after `s->names` so a DECLARED nested type of the link still wins —
        // which is §2.7's own order, "declared or inherited", declared first.
        if (NestedTypeSymbol* inherited =
                findInheritedNestedType(ctx_, link, name, refArity,
                                        &arityMismatch))
            return inherited;
    }
    // fix #7084 (§2.2, §2.3, Appendix C.1, v0.343): §2.2's arity rule reads
    //
    //   "Arity selects among the types rule 1 of §2.7 finds for an
    //    identifier: a reference resolves to the first, in that rule's order,
    //    whose arity its type-argument list fixes; where none has that arity,
    //    it resolves to the first of them and is Appendix C.1's arity error,
    //    never an alias, a member or a module prefix."
    //
    // The walk above ended with NOTHING bound, and the candidate it found is an
    // inherited nested type whose arity the reference does NOT fix. §2.2's
    // fallback — "where NONE has that arity" — is the CONDITION for resolving
    // to it, so it may be bound only after the other rule-1 candidate sources
    // have been consulted. Two of them are not visible to this walk:
    //
    //   * the §2.3 ALWAYS-AVAILABLE names, which the CALLER resolves (Slice
    //     S24) whenever this returns null; and
    //   * the §2.2 AMBIGUOUS-IMPORT set, which the CALLER reports (its
    //     `ambiguousImportNames_` arm) whenever this returns null.
    //
    // Both are consulted below, so a name one of them owns is never stolen by
    // the fallback:
    //
    //   * The always-available name's arity is compared with the reference's
    //     EXACTLY as Slice S24 compares them — including the §2.3 Row 5
    //     sentinel `kBuiltinTaskLike`, which means the `Task` family is
    //     available at arity 0 AND 1 ("Importing `System.Threading` is not
    //     required to use the `Task` family", §2.3). When the always-
    //     available name HAS the reference's arity it is a candidate of that
    //     arity, so §2.2's fallback does not apply ("where none has that
    //     arity"), and the caller resolves the always-available name instead —
    //     §2.7 rule 1's own worked example: "`Array<int>` passes over it to
    //     the always-available `Array<T>`" (an arity-mismatched candidate is
    //     PASSED OVER, not fatal).
    //   * The ambiguous-import set is consulted at the reference's arity:
    //     two imported modules exporting the same (name, arity) make the bare
    //     name ambiguous (§2.2), and that diagnostic must not be swallowed by
    //     the fallback.
    //
    // Only when NEITHER has the name does §2.2's fallback apply: the
    // reference "resolves to the first of them" — that inherited nested type —
    // and is Appendix C.1's arity error. Returning it binds the name, and the
    // ordinary generic-arity check (the one the LEXICAL twin of this shape —
    // a nested type in a type's OWN body — already reaches) reports it.
    //
    // Before this, the arity-mismatched candidate was skipped and the name
    // was left unresolved, so the diagnostic was "unresolved type name `N`" —
    // LESS specific than the lexical twin's "generic-argument count does not
    // match type's generic-parameter count", and not the diagnostic §2.2
    // names for this shape.
    if (arityMismatch) {
        int builtinAr = builtinTypeArity(name);
        if (builtinAr != kNotBuiltin) {
            // The same comparison Slice S24 makes (the sentinel means arity 0
            // AND 1), so the two sites cannot disagree about whether the
            // always-available name is a candidate of the reference's arity.
            bool ok = (builtinAr == kBuiltinTaskLike)
                          ? (refArity == 0 || refArity == 1)
                          : (refArity == static_cast<std::size_t>(builtinAr));
            if (ok) return nullptr;  // the always-available name owns it
        }
        if (!ambiguousImportNames_.empty() &&
            ambiguousImportNames_.count(
                std::make_pair(std::string(name), refArity)))
            return nullptr;  // §2.2's collision diagnostic stands
        return arityMismatch;
    }
    return nullptr;
}

TypeRef* Resolver::resolveType(const ast::Type& t, Scope* scope) {
    auto* ref = ctx_.makeTypeRef();
    ref->astNode = &t;
    ref->nullable = t.nullable;
    switch (t.kind) {
        case ast::TypeKind::Unit:
            ref->kind = TypeRef::Kind::Unit;
            break;
        case ast::TypeKind::InlineArray:
            ref->kind = TypeRef::Kind::InlineArray;
            ref->arraySize = t.arraySize.get();
            ref->arrayOwned = t.arrayOwned;
            if (t.arrayElement) {
                ref->arrayElement = resolveType(*t.arrayElement, scope);
                // §15.1 (#953): an inline array may not be the element of
                // another inline array (`[N][M]T`). Multi-dimensional inline
                // arrays are deferred ("The current spec admits only
                // one-dimensional inline arrays"). It was silently accepted and
                // literal initialization miscompiled (garbage/OOB reads).
                if (ref->arrayElement &&
                    ref->arrayElement->kind == TypeRef::Kind::InlineArray) {
                    reportNestedInlineArrayError(t.span.begin);
                }
                // fix (§15.1.1 v0.307, rule-corpus case s15_1_1_0002): "The
                // form `[N owned]T` ... T must be a class or interface type;
                // value types and
                // runtime-managed reference types are not admitted with the
                // `owned` marker." No check enforced this at all for a
                // CONCRETE element type (`[3 owned]int`, `[2 owned]Connection`
                // where Connection is a record, …) — it compiled cleanly.
                // Reuse the shared owning-collection element predicate
                // (`owningElementBadDesc`, stdlib §4.2 / spec §14.4): it
                // already classifies Primitive/Function/Unit/InlineArray/
                // Record/Enum/Choice/value-builtin as bad and Class/
                // Interface as admitted, matching this rule's "class or
                // interface" restriction exactly (§14.4's own restricted-
                // list note cites this very rule as its parallel). A BARE
                // GENERIC TYPE PARAMETER also returns "" (admitted) from
                // that predicate — correct here too, but only provisionally:
                // §15.1.1 says the restriction is checked "at instantiation"
                // for that case (paralleling §28.5's generic-owned-field
                // check). fix #4678: record such a site here (mirrors the
                // owning-collection recorder below in resolveNamed, same
                // shape: `owningElementBadDesc` empty + a bare single-part
                // Named element with no declaration and no generic args, not
                // shadowed by the current generic METHOD) so
                // checkOwningInlineArrayElementInstantiations() (Pass 2) can
                // re-run the same predicate against each concrete
                // instantiation of the enclosing generic type, e.g.
                // `Pool<string>` at a field-type mention (#4367's ruling,
                // v0.300: a field-type mention is an instantiation site).
                if (t.arrayOwned) {
                    std::string badDesc = owningElementBadDesc(ref->arrayElement);
                    if (badDesc.empty() && ref->arrayElement &&
                        ref->arrayElement->kind == TypeRef::Kind::Named &&
                        !ref->arrayElement->declaration &&
                        ref->arrayElement->astNode &&
                        ref->arrayElement->astNode->name &&
                        ref->arrayElement->astNode->name->parts.size() == 1 &&
                        ref->arrayElement->genericArgs.empty() &&
                        currentOuterType_) {
                        // Same shadowing guard as the owning-collection
                        // recorder (fix #2742): a generic METHOD's own type
                        // parameter of the same name denotes the method's
                        // binding, not the enclosing type's, and the
                        // method's bindings are not tracked in
                        // instantiations_ at all.
                        std::string_view elName =
                            ref->arrayElement->headName();
                        if (!elName.empty() &&
                            !nameBoundByCurrentMethod(elName))
                            owningInlineArrayElementSites_.push_back(
                                {elName, &t, currentOuterType_});
                    }
                    if (!badDesc.empty()) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("`[N owned]T` requires T to be a "
                                        "class or interface type (\xC2\xA7"
                                        "15.1.1) \xE2\x80\x94 here T is ") +
                            badDesc +
                            ", which has no disposal obligation and cannot "
                            "be owned by an inline array's slots");
                    }
                }
            }
            // §15.1 (issue #734): N must be a compile-time integer expression
            // (integer literals, `const` declarations, and arithmetic on these).
            // Fold N to TypeRef::arraySizeValue so codegen builds a proper
            // `[N x T]` array type rather than a flat scalar (which yields
            // malformed element GEPs). Unfoldable sizes leave the value at -1
            // (codegen falls back to the scalar default).
            if (const ast::Expr* sz = t.arraySize.get()) {
                if (auto v = foldIntConstExpr(*sz, scope, 0)) {
                    // §15.1: "N must be greater than zero; `[0]T` is a compile
                    // error." A zero- (or negative-) sized inline array has no
                    // valid storage; it was silently accepted (a degenerate
                    // `[0 x T]`). Report and leave arraySizeValue unfolded.
                    if (*v <= 0) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            "an inline-array size must be greater than zero — "
                            "`[0]T` is not a valid type (§15.1)");
                    } else {
                        ref->arraySizeValue = *v;
                    }
                } else if (auto sf = findConstShiftDomainFaultInScope(*sz,
                                                                      scope);
                           sf.found) {
                    // §6.5 / §17.14 (v0.242, #3045): a size that did not fold
                    // because a constant shift count is outside the left
                    // operand's `0..width−1` domain is an evaluation FAULT —
                    // "a compile error at the constant expression" (§17.14) —
                    // not merely "unfoldable". `[1 << 40]int` used to fold to
                    // `[1 << 8]int` = `[256]int` under the retired masking
                    // rule; leaving it unfoldable would silently degrade the
                    // type to codegen's scalar fallback. Unlike a `const`
                    // initializer or an enum member value, an inline-array
                    // SIZE expression is not visited by ExprTC, so this is the
                    // only place the fault can be reported — no duplicate.
                    ctx_.diagnostics().report(
                        Severity::Error, sz->span.begin,
                        std::string("an inline-array size shifts by ") +
                        std::to_string(sf.count) +
                        ", outside the left operand's `0.." +
                        std::to_string(sf.width - 1) +
                        "` domain — a constant shift count outside the domain "
                        "is a compile error at the constant expression "
                        "(§6.5/§17.14); write `(k & " +
                        std::to_string(sf.width - 1) +
                        ")` if the modular count is intended");
                } else if (findConstDivOverflowInScope(*sz, scope)) {
                    // fix #11461 (§6.1 / §17.14, v0.377): the size divides
                    // the most negative `long` value by -1 — the one integer
                    // division whose quotient is not representable. The fold
                    // declines it (the host's signed division traps on that
                    // pair, and the compiler used to die with a SIGFPE and no
                    // diagnostic), so without this probe the size would
                    // silently degrade to codegen's scalar fallback. As with
                    // the shift-domain fault above, an inline-array SIZE
                    // expression is not visited by ExprTC, so this is the
                    // only place the fault can be reported.
                    ctx_.diagnostics().report(
                        Severity::Error, sz->span.begin,
                        "an inline-array size overflows: " +
                        sema::constDivOverflowFaultText());
                    ref->arraySizeFaultReported = true;
                } else if (findConstArithOverflowInScope(*sz, scope)) {
                    // fix #11499 (§6.1 / §6.2 / §17.14, v0.377): the size's
                    // `+`, `-` or `*` overflows — its mathematical result has
                    // no 64-bit representation. The fold declines it (the
                    // host's signed arithmetic is undefined on an overflow,
                    // and the overflow is an evaluation fault), so without
                    // this probe the size would silently degrade to codegen's
                    // scalar fallback. As with the faults above, an
                    // inline-array SIZE expression is not visited by ExprTC,
                    // so this is the only place the fault can be reported.
                    ctx_.diagnostics().report(
                        Severity::Error, sz->span.begin,
                        "an inline-array size overflows: " +
                        sema::constArithOverflowFaultText());
                    ref->arraySizeFaultReported = true;
                } else if (findConstDivByZeroInScope(*sz, scope)) {
                    // fix #11497 (§15.1 / §17.14, v0.377): the size divides
                    // by zero — an evaluation fault, so a compile error at the
                    // size expression (§17.14), never a deferred runtime
                    // fault and never an LLVM-internal complaint about the
                    // index arithmetic. The fold declines it (the divisor is
                    // zero), so without this probe the size would silently
                    // degrade to codegen's scalar fallback: a local's
                    // reached LLVM as a malformed GEP ("Invalid indices for
                    // GEP pointer type!"), and a field's was given ONE
                    // element instead of the size's.
                    ctx_.diagnostics().report(
                        Severity::Error, sz->span.begin,
                        sema::constSizeDivByZeroFaultText());
                    ref->arraySizeFaultReported = true;
                }
            }
            break;
        case ast::TypeKind::Function:
            ref->kind = TypeRef::Kind::Function;
            ref->funcReturnOwned = t.funcReturnOwned;
            for (const auto& p : t.funcParams) {
                TypeRef::FuncParam fp;
                fp.modifier = p.modifier;
                fp.name = p.name;
                if (p.type) fp.type = resolveType(*p.type, scope);
                // per §28.14 / A.6 FuncParamMods (v0.175): `scoped` is valid
                // only on a function-typed position inside a function type.
                if (fp.modifier == "scoped")
                    checkScopedIsFunctionTyped(p.type.get(), scope, p.name,
                                               "parameter", t.span.begin);
                // §28.1 "Type requirement" (v0.193): an `owned` (or `out
                // owned`) function-type parameter slot must carry a class,
                // interface, or bare-type-parameter type (move-only value
                // types admitted-redundant). `(owned int) -> ()` is rejected.
                if (fp.modifier == "owned" || fp.modifier == "out owned")
                    checkOwnedDeclType(fp.type, t.span.begin,
                                       "a function-type parameter slot");
                ref->funcParams.push_back(std::move(fp));
            }
            if (t.funcReturn) {
                ref->funcReturn = resolveType(*t.funcReturn, scope);
                // §28.1 "Type requirement" (v0.193): an `owned` function-type
                // return slot (`() -> owned T`) has the same type requirement.
                if (ref->funcReturnOwned)
                    checkOwnedDeclType(ref->funcReturn, t.span.begin,
                                       "a function-type return slot");
            }
            // §22.3 (v0.338, #5986): record a function type that carries a
            // `ref` slot; checkRefSlotFunctionTypes() decides it once every
            // choice is classified.
            for (const auto& fp : ref->funcParams) {
                if (fp.modifier == "ref") {
                    refSlotFunctionSites_.push_back({&t, ref});
                    break;
                }
            }
            break;
        case ast::TypeKind::Named:
            resolveNamed(t, scope, *ref);
            break;
    }
    ctx_.setResolvedType(&t, ref);
    return ref;
}

// §28.14 / §22.3 (v0.175; extended v0.180 #1439/#1545): `scoped` is valid on
// a FUNCTION-typed parameter/field (the original storage-bounded-capture
// form) OR a CLASS- or INTERFACE-typed parameter (v0.180's "scoped
// construction": the callee stores the *borrow* in a direct non-owned field
// instead of storing a callback in a `scoped` field — §28.14 "Class- and
// interface-typed `scoped` parameters"). A value-typed builtin (DateTime,
// TimeSpan, Guid, CancellationToken — TypeDeclKind::Class with
// isValueBuiltin) is excluded: those are copied, not borrowed, so `scoped`
// on one is vacuous. The check runs on the RESOLVED type so a type alias is
// admitted transparently. A nullable function type (`(() -> ())?`) or
// nullable class/interface type (`Stream?`) is admitted — the natural shape
// of a clearable `scoped` field. An unresolved (Error) type stays silent
// (the resolution error was already reported; no cascade).
void Resolver::checkScopedIsFunctionTyped(const ast::Type* declaredType,
                                          Scope* scope, std::string_view name,
                                          std::string_view what,
                                          SourceLocation loc) {
    if (!declaredType) return;
    TypeRef* rt = ctx_.resolvedType(*declaredType);
    if (!rt) rt = resolveType(*declaredType, scope);
    if (!rt || rt->kind == TypeRef::Kind::Error) return;
    if (rt->kind == TypeRef::Kind::Function) return;
    if (rt->kind == TypeRef::Kind::Named && rt->declaration &&
        !rt->declaration->isValueBuiltin &&
        (rt->declaration->kind == ast::TypeDeclKind::Class ||
         rt->declaration->kind == ast::TypeDeclKind::Interface))
        return;
    ctx_.diagnostics().report(
        Severity::Error, loc,
        std::string("`scoped` is valid only on a function-typed, class-"
                     "typed, or interface-typed ") +
        std::string(what) + " (§22.3, §28.14 v0.175/v0.180); `" +
        std::string(name) + "` does not have any of those types");
}

// §28.1 "Type requirement" (v0.193; bare-type-parameter arm v0.196). See the
// declaration in TypeResolution_impl.hpp for the full contract. The
// classification mirrors the owning-collection element-type check in
// resolveNamed (which enforces the same "value types have no disposal
// obligation and cannot be owned" rule for stdlib §4.2 owning collections),
// with one difference: §28.1 ADMITS a move-only value type (an owning inline
// array, §15.3) — the modifier is redundant there but not an error — whereas
// an owning collection rejects an inline-array element outright.
void Resolver::checkOwnedDeclType(const TypeRef* t, SourceLocation loc,
                                  std::string_view positionDesc) {
    if (!t) return;
    // §28.1 (v0.196, #1817): is the bare type parameter `param` constrained
    // `where param: value` — the one bound that excludes class and interface
    // substitutions outright? Consult the current method/operator's own clauses
    // (currentMethodConstraints_) UNION the enclosing type's clauses
    // (currentOuterType_'s TypeDecl). NARROW by design: only the `value`
    // constraint-item kind triggers; other exclusion shapes (a sealed-value
    // bound, an enum bound) are deliberately NOT decided here — under-rejecting
    // is the safe direction (over-rejecting would close valid mixed-domain
    // generics whose class/interface substitutions the marker is meant for).
    auto hasValueConstraint = [&](std::string_view param) -> bool {
        auto scan = [&](const std::vector<ast::GenericConstraint>& gcs) -> bool {
            for (const auto& gc : gcs) {
                if (gc.typeParam != param) continue;
                for (const auto& item : gc.items)
                    if (item.kind == "value") return true;
            }
            return false;
        };
        if (currentMethodConstraints_ && scan(*currentMethodConstraints_))
            return true;
        if (currentOuterType_) {
            if (auto* td = dynamic_cast<const ast::TypeDecl*>(
                    currentOuterType_->decl))
                if (scan(td->genericConstraints)) return true;
        }
        return false;
    };
    std::string badDesc;
    switch (t->kind) {
    case TypeRef::Kind::Error:
        return;  // resolution already failed — suppress cascade diagnostics.
    case TypeRef::Kind::Unit:
        badDesc = "the unit type `()`";
        break;
    case TypeRef::Kind::Function:
        // §28.5 / §28.9: function values are runtime-managed, so a
        // function-typed field carries no disposal obligation to
        // transfer (§28.5 bullet 4). Spec text says "Function-typed
        // fields may not be `owned`" — the "function-typed" wording is
        // what corpus cases (`diagnostic:` substring) pin.
        badDesc = "a function-typed value (a runtime-managed reference type, §28.9)";
        break;
    case TypeRef::Kind::Primitive:
        // fix #8118 (§28.1 / §8.1 / §28.5, v0.355): `Object` is the ROOT
        // CLASS (§8.1: `public class Object`), not a primitive value type.
        // §28.1's "Type requirement" admits `owned` on "a class type other
        // than `Type`" and names `Object` EXPLICITLY: "`Object` is such a
        // class type (§8.1), here and at an `owned` field (§28.5): the marker
        // transfers whatever value the position holds, and a runtime-managed
        // value there — a boxed value, a `string`, a function value — carries
        // no obligation, the discharge points disposing nothing for it
        // (§8.7)". The owner ruling on #7921 (v0.355) takes reading (A):
        // admit it, "wherever §28.1/§28.5 admit a class type". The old arm
        // reported "a primitive value type" of `Object` — a statement the
        // spec makes FALSE of `Object` in as many words, and the diagnostic
        // the issue quotes.
        //
        // This is the SAME classification the owning-collection element check
        // already makes (`owningElementBadDesc`, fix #5250 — "Object is a
        // class — admitted"), so the two agree by construction.
        if (t->primitive == PrimitiveType::Object)
            break;  // admitted — badDesc stays empty
        // `string` is a runtime-managed reference type (§28.9) and every other
        // primitive carries no disposal obligation to transfer, so all are
        // rejected. This matches the owning-collection element-type check,
        // whose "value types have no disposal obligation" reasoning §28.1
        // explicitly aligns with ("the same reasoning as §28.5's field
        // restriction").
        badDesc = t->primitive == PrimitiveType::String
            ? "`string` (a runtime-managed reference type)"
            : "a primitive value type";
        break;
    case TypeRef::Kind::InlineArray:
        // §15.3: an owning inline array (`[N owned]T` / `[N owned]T?`) is a
        // move-only value type — the modifier is admitted-but-redundant (its
        // own move semantics already transfer the obligation), so accept with
        // no diagnostic. A non-owning inline array is a plain value type and
        // rejects the marker.
        if (t->arrayOwned) return;
        badDesc = "a non-owning inline array (a value type)";
        break;
    case TypeRef::Kind::Named: {
        const TypeSymbol* ts = t->declaration;
        if (ts) {
            if (ts->isValueBuiltin)
                badDesc = "a value-type builtin";
            else if (ts->kind == ast::TypeDeclKind::Record)
                badDesc = "a record (value type)";
            else if (ts->kind == ast::TypeDeclKind::Enum)
                badDesc = "an enum (value type)";
            // Class or Interface → admitted; badDesc stays empty.
        } else {
            // No TypeSymbol: a bare type parameter OR a builtin whose Named
            // TypeRef intentionally carries declaration=null. The value-type
            // builtins (DateTime/Guid/… — isValueBuiltinByName, #1463) reject;
            // the class/interface builtins (Array<T>, Task, …) and bare type
            // parameters are admitted. A bare type parameter is admitted here
            // unless it is constrained `where T: value` (§28.1 v0.196, #1817):
            // that parameter can never be a class or interface, so the marker
            // could never be more than redundant — reject at the declaration,
            // the one decidable point. The per-instantiation erasure of the
            // marker at value/runtime-managed substitutions of an otherwise-
            // unconstrained bare parameter is the rest of #1817, not this check.
            std::string_view nm = t->headName();
            if (isValueBuiltinByName(nm)) {
                badDesc = "a value-type builtin";
            } else if (nm == "Type") {
                // §28.9 (v0.300, #4393): `Type` is runtime-managed — the runtime
                // holds exactly one instance per type for the life of the process,
                // and user code never allocates one, so no holder acquires an
                // obligation. `owned Type` is inadmissible at every position
                // §28.1 lists (and is the named-but-declaration=null member of
                // §28.9's runtime-managed family at this check site; `string` is
                // the other runtime-managed member and is handled in the
                // `Primitive` arm above by `PrimitiveType::String`). The same
                // message the `Primitive`-arm `string` reject emits, framed for
                // `Type` and citing §28.9 alongside §28.1.
                badDesc = "the runtime `Type` token (a runtime-managed "
                          "reference type, §28.9)";
            } else if (hasValueConstraint(nm)) {
                // §28.1 (v0.196): "A declaration whose constraints exclude class
                // and interface substitutions outright (`where T: value`) rejects
                // the marker at the declaration." Emit the bare-parameter-specific
                // diagnostic directly (the generic message below names a bare type
                // parameter as admissible, which would contradict this reject).
                SourceLocation dloc = loc;
                if (t->astNode && t->astNode->span.begin.line != 0)
                    dloc = t->astNode->span.begin;
                ctx_.diagnostics().report(
                    Severity::Error, dloc,
                    "`owned` is not admissible on " + std::string(positionDesc) +
                    " of type a type parameter that can never be a class or "
                    "interface (`where " + std::string(nm) + ": value`) (§28.1)");
                return;
            }
        }
        break;
    }
    }
    if (badDesc.empty()) return;
    // Prefer the offending type's own source span when the parser populated one
    // (a line of 0 means it did not — function-type nodes and some lambda-param
    // annotations carry no span); otherwise fall back to the caller-supplied
    // position (the enclosing method/operator decl).
    if (t->astNode && t->astNode->span.begin.line != 0)
        loc = t->astNode->span.begin;
    ctx_.diagnostics().report(
        Severity::Error, loc,
        "`owned` is not admissible on " + std::string(positionDesc) +
        " of type " + badDesc +
        " — such a value carries no disposal obligation to transfer; `owned` "
        "requires a class type, an interface type, or a bare type parameter "
        "(§28.1)");
}

// §28.14 (v0.180, #1606): a `scoped` parameter on a STATIC method is admitted
// only when the method's return is `owned`, so that a call site can resolve
// bounding form 2 (a `using var` initializer) or form 3 (an `owned` field of
// `this`) for the stored value. A static method with no `owned` return has no
// receiver, no constructed object, and no instance to hold the stored value —
// nothing could ever bound the storage — so declaring `scoped` there is a
// compile error. Non-static methods are unaffected (form 5 resolves the
// receiver as the bounding object). AST-level check: `isStatic` and
// `returnOwned` are both parsed flags, so this needs no type resolution.
void Resolver::checkScopedStaticNeedsOwnedReturn(
    const std::vector<ast::Param>& params, bool isStatic, bool returnOwned,
    std::string_view methodName, SourceLocation loc) {
    if (!isStatic || returnOwned) return;
    for (const auto& p : params) {
        if (p.modifier != "scoped") continue;
        ctx_.diagnostics().report(
            Severity::Error, loc,
            std::string("`scoped` on parameter `") + std::string(p.name) +
            "` of static method `" + std::string(methodName) +
            "` requires the method to have an `owned` return (§28.14 "
            "v0.180); a static method with no `owned` return has no "
            "receiver, constructed object, or instance to bound the stored "
            "value");
        return;  // one diagnostic per method is enough.
    }
}

// §22.4 (v0.183, #1585): validate the placement of a `when true`/`when false`
// out-nullability postcondition. It is admitted only on an `out`/`out owned`
// parameter of nullable type in a bool-returning method; anywhere else is a
// compile error (A.5 OutNullPostcond / §22.4).
void Resolver::checkOutNullPostcond(const std::vector<ast::Param>& params,
                                    const ast::Type* returnType, Scope* scope,
                                    SourceLocation loc) {
    // The enclosing method must return `bool`. `returnType` is null in a
    // non-method context or a void method — in either case the clause is
    // rejected. Resolve leniently: an already-Error return type stays silent.
    TypeRef* rt = nullptr;
    if (returnType) {
        rt = ctx_.resolvedType(*returnType);
        if (!rt) rt = resolveType(*returnType, scope);
    }
    const bool returnsBool = rt && rt->kind == TypeRef::Kind::Primitive &&
                             rt->primitive == PrimitiveType::Bool;
    for (const auto& p : params) {
        if (p.outNullPostcond == ast::OutNullWhen::None) continue;
        const std::string clause =
            p.outNullPostcond == ast::OutNullWhen::WhenTrue ? "when true"
                                                            : "when false";
        // Must be `out` or `out owned`.
        if (p.modifier != "out" && p.modifier != "out owned") {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "a `" + clause +
                    "` nullability postcondition is admitted only on an `out` "
                    "or `out owned` parameter (§22.4); `" +
                    std::string(p.name) + "` is not an out parameter");
            continue;
        }
        // The enclosing method must return `bool`.
        if (!returnsBool) {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "a `" + clause +
                    "` nullability postcondition is admitted only in a "
                    "`bool`-returning method (§22.4)");
        }
        // The parameter type must be nullable (the false-return path assigns
        // `null`; the clause narrows away that nullability on the stated
        // return). Skip an unresolved/Error type to avoid cascading.
        TypeRef* pt = p.type ? ctx_.resolvedType(*p.type) : nullptr;
        if (!pt && p.type) pt = resolveType(*p.type, scope);
        if (pt && pt->kind != TypeRef::Kind::Error && !pt->nullable) {
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "a `" + clause +
                    "` nullability postcondition requires a nullable parameter "
                    "type (§22.4); `" +
                    std::string(p.name) + "` is non-nullable");
        }
    }
}

// fix #3619 (§17.14 / #3619, v0.286): the ONE Resolver-side identifier
// resolver for a compile-time integer constant — see the declaration in
// TypeResolution_impl.hpp. A bare name is a `const` whose initializer is
// itself an int-const expression. Member consts live on the enclosing type
// (tracked by currentOuterType_) and its class base chain; module/enclosing-
// scope consts are reached through the lexical `scope`. (Local consts are
// not yet registered at type-resolution time — see resolveTypesInBody — so a
// local-const size is not foldable here; the ExprTypecheck pass folds those,
// where locals are in scope.) Before this fix, `foldIntConstExpr` and
// `findConstShiftDomainFaultInScope` each spelled this closure inline,
// verbatim identical to each other.
std::optional<long long> Resolver::resolveConstIdentInScope(
    std::string_view name, int d, Scope* scope) {
    auto resolve = [this, scope](std::string_view n, int dd) {
        return resolveConstIdentInScope(n, dd, scope);
    };
    // The class-level const of the ENCLOSING type (or of its class base
    // chain) — the ONE reader, shared with the QUALIFIED spelling
    // (`resolveQualifiedConstMember`), so the two spellings of a class-level
    // const cannot read it differently.
    bool found = false;
    if (auto v = resolveConstMemberInType(currentOuterType_, name, d, scope,
                                          &found))
        return v;
    if (found) return std::nullopt;  // found, but its value does not fold

    // #4591: AST-ONLY on purpose — unlike the currentOuterType_ walk above,
    // this arm can never observe a `ConstMemberSymbol` at all (imported OR
    // local), so it needs no `cms->intValue` fallback of its own. Per §2.7
    // rule 1 (v0.306), a bare name reaches a `const` ONLY through "the
    // enclosing type's accessible members, inherited included" — exactly the
    // currentOuterType_ + class-base-chain walk above, which #3230 already
    // covers. "The current module's declarations" and "imported bare names"
    // that rule 1 reaches AFTER the enclosing type are never `const`:
    // `ast::ConstDecl` is an A.4 Member production, reachable only inside a
    // type body (A.2's `TopDecl` admits no bare `const`), so `lookupName`
    // walking `scope` here — built from `Scope::names` insertions across
    // TypeResolution_Names.cpp/Checks.cpp — only ever yields a `TypeSymbol` /
    // `TypeAliasSymbol` / `NestedTypeSymbol` / a generic-param `nullptr`
    // marker; grepped exhaustively, no insertion site ever stores a
    // `ConstMemberSymbol`. Verified with a live two-module build (issue
    // #4591): a bare reference to another class's const — same-module
    // unrelated class, nested-type-to-enclosing-type, and cross-module
    // unrelated importing class, local AND imported — is rejected at
    // general expression resolution with "unresolved identifier `K`"
    // *before* this arm would matter, for both a local and an imported `K`.
    // The one live path (inheritance) is arm one, already fixed by #3230.
    if (Symbol* s = lookupName(name, scope))
        if (auto* cd = dynamic_cast<const ast::ConstDecl*>(s->decl))
            if (cd->value)
                return foldIntConst(*cd->value, resolve, d + 1);
    return std::nullopt;
}

// fix #11497 (§15.1 / §17.14 / §22.12, v0.377): the ONE class-level const
// READER — the value of the member const `name` of `ts` or of its class base
// chain.
//
// WHY A SHARED READER. A class-level const's value lives in TWO carriers: the
// AST initializer (a LOCAL const) and the typed value the loader populated (an
// IMPORTED const, which has no AST at all). Reading the AST carrier is the
// class-3 seam the imported-symbol ratchet counts
// (scripts/check_imported_symbol_reads.py): for an imported symbol the AST is
// null, so the read must be paired with the typed-value fallback — #3230's
// shape. Keeping that pair at ONE site means the BARE spelling (a name in the
// enclosing type) and the QUALIFIED spelling (`K.N`, another class's const)
// cannot read a class-level const differently, and the file's class-3 count
// does not rise.
//
// `found` says whether the const was FOUND — the value may still be
// unevaluable (a const whose initializer does not fold). The walk stops at a
// FOUND const (the base chain is not searched for another const of the same
// name), and CONTINUES past a const that is found but has no value.
std::optional<long long> Resolver::resolveConstMemberInType(
    TypeSymbol* ts, std::string_view name, int d, Scope* scope, bool* found) {
    if (found) *found = false;
    auto resolve = [this, scope](std::string_view n, int dd) {
        return resolveConstIdentInScope(n, dd, scope);
    };
    for (; ts;) {
        for (Symbol* m : ts->members)
            if (auto* cms = dynamic_cast<ConstMemberSymbol*>(m))
                if (cms->name == name) {
                    // fix #3230 (§17.14 / §15.1 / §22.12; family M11 of
                    // umbrella #3152): an IMPORTED class-level const has
                    // no AST ConstDecl (the symbol is reconstructed from
                    // dependency metadata, fix #328's reconstruction), so
                    // the AST path's `cd->value` is unevaluable and the
                    // fold would silently return nullopt — leaving
                    // `arraySizeValue` at -1, the §5.1 narrowing
                    // unchecked, and the case-pattern range ungated. Fall
                    // back to the typed value the loader populated
                    // (parseImportedConstIntText in ModuleLoader.cpp).
                    // The `if (cd) /` `if (cd->value)` pair is wrapped
                    // here in braces (not as a chained `else if`) so the
                    // `else` binds to the OUTER `if (auto* cd = ...)`,
                    // not to `if (cd->value)` — otherwise the imported
                    // case (`cd == nullptr`) would fall off the chain
                    // with no diagnostic and no fold. // per §17.14
                    if (auto* cd = dynamic_cast<const ast::ConstDecl*>(
                            cms->decl)) {
                        if (cd->value) {
                            if (found) *found = true;
                            return foldIntConst(*cd->value, resolve, d + 1);
                        }
                    } else if (cms->intValue) {
                        if (found) *found = true;
                        return *cms->intValue;
                    }
                }
        TypeSymbol* nb = nullptr;
        for (TypeSymbol* base : ts->baseTypes)
            if (base && base->kind == ast::TypeDeclKind::Class) {
                nb = base;
                break;
            }
        ts = nb;
    }
    return std::nullopt;
}

std::optional<long long> Resolver::foldIntConstExpr(const ast::Expr& e,
                                                    Scope* scope, int depth) {
    std::function<std::optional<long long>(std::string_view, int)> resolve =
        [this, scope](std::string_view name, int d) {
            return resolveConstIdentInScope(name, d, scope);
        };
    // fix #11497 (§15.1 / §17.14 / §22.12, v0.377): a QUALIFIED class-level
    // const — `K.N` — is a `const` reference like any other (§2.7 rule 1 /
    // §22.12), so a constant expression may name one. The shared folder's
    // member-access arm asks the caller to resolve it, so an inline-array
    // SIZE can name a const of another class the way it names one of its own.
    std::function<std::optional<long long>(
        const ast::Expr& base, std::string_view member, bool& errorSeen)>
        resolveMember = [this, scope](const ast::Expr& base,
                                      std::string_view member,
                                      bool& errorSeen) {
            // The callback's contract is the enum-value one: nullopt with
            // `errorSeen` set means "an error was already reported". This
            // resolver reports nothing, so the flag stays clear.
            (void)errorSeen;
            return resolveQualifiedConstMember(base, member, scope);
        };
    return foldIntConst(e, resolve, depth, resolveMember);
}

// fix #11497 (§15.1 / §17.14 / §22.12, v0.377): the value of a QUALIFIED
// class-level const — `K.N` — for a constant expression that needs it.
//
// §15.1's Size: "N must be a constant expression of integer type (§17.14):
// integer literals, `const` references, and arithmetic on these (e.g.
// `[BufferSize * 2]byte`) are the common forms." A `const` reference of the
// QUALIFIED spelling is a `const` reference like any other (§2.7 rule 1,
// §22.12), so a size may name one.
//
// MEASURED: `var a: [K.N]int` (K.N a class-level const = 4) did not fold —
// the shared folder's member-access arm had no resolver here — so the size
// stayed unfolded: a LOCAL's reached LLVM as a malformed GEP ("Invalid
// indices for GEP pointer type!"), and a FIELD's `[K.N]int` was silently
// given ONE element instead of four.
std::optional<long long> Resolver::resolveQualifiedConstMember(
    const ast::Expr& base, std::string_view member, Scope* scope) {
    // The base must be a type name.
    const auto* head = dynamic_cast<const ast::IdentifierExpr*>(&base);
    if (!head) return std::nullopt;
    // The type: the current module's own types (§2.7 rule 1), then the
    // imported modules' exported types (§2.7 rule 2).
    TypeSymbol* owner = nullptr;
    for (TypeSymbol* ts : selfModuleTypes_)
        if (ts && ts->name == head->name) {
            owner = ts;
            break;
        }
    if (!owner)
        for (const std::string& modName : sourceImports_) {
            const auto* exported = ctx_.importedTypesOf(modName);
            if (!exported) continue;
            for (TypeSymbol* ts : *exported)
                if (ts && ts->name == head->name) {
                    owner = ts;
                    break;
                }
            if (owner) break;
        }
    if (!owner) return std::nullopt;
    // The member: a class-level const of that type (§22.12) — read by the
    // ONE shared reader, the same one a BARE name uses, so the two
    // spellings of a class-level const cannot differ (and the file's
    // class-3 read count does not rise).
    bool found = false;
    if (auto v = resolveConstMemberInType(owner, member, 1, scope, &found))
        return v;
    return std::nullopt;
}

// §6.5 / §17.14 (v0.242, #3045) — see the declaration. Shares
// `resolveConstIdentInScope` with `foldIntConstExpr` (fix #3619) so the
// probe and the fold agree on every const value they can see.
ConstShiftDomainFault Resolver::findConstShiftDomainFaultInScope(
    const ast::Expr& e, Scope* scope) {
    std::function<std::optional<long long>(std::string_view, int)> resolve =
        [this, scope](std::string_view name, int d) {
            return resolveConstIdentInScope(name, d, scope);
        };
    return findConstShiftDomainFault(e, resolve);
}

// fix #11461 (§6.1 / §17.14, v0.377): the sibling probe — the ONE integer
// division whose quotient is not representable (`long.MinValue / -1`).
bool Resolver::findConstDivOverflowInScope(const ast::Expr& e, Scope* scope) {
    std::function<std::optional<long long>(std::string_view, int)> resolve =
        [this, scope](std::string_view name, int d) {
            return resolveConstIdentInScope(name, d, scope);
        };
    return sema::containsConstDivOverflow(e, resolve);
}

// fix #11499 (§6.1 / §6.2 / §17.14, v0.377): the sibling probe for the
// ARITHMETIC overflow — a `+`, `-` or `*` whose exact mathematical result
// has no 64-bit representation. The fold declines it (the host's signed
// arithmetic is undefined on an overflow, and the overflow is an evaluation
// fault), so this probe finds it.
bool Resolver::findConstArithOverflowInScope(const ast::Expr& e,
                                              Scope* scope) {
    std::function<std::optional<long long>(std::string_view, int)> resolve =
        [this, scope](std::string_view name, int d) {
            return resolveConstIdentInScope(name, d, scope);
        };
    return sema::containsConstArithOverflow(e, resolve);
}

// fix #11497 (§15.1 / §17.14, v0.377): the sibling probe for the
// DIVISION BY ZERO at an inline-array size. The fold declines a division by
// zero (the divisor is zero), so without this probe the size would silently
// degrade to codegen's scalar fallback — a malformed GEP for a local, and a
// wrongly sized array for a field.
//
// The PROVEN reading (`requireProvenZero`): a divisor that FOLDS TO ZERO is
// a fault; a divisor that cannot be folded yet is not. At the resolver's
// stage a size's operands may name a LOCAL const, which is not bound yet
// (ExprTC folds those sizes later), so the conservative reading would
// report a division by zero for a size that is perfectly well formed.
bool Resolver::findConstDivByZeroInScope(const ast::Expr& e, Scope* scope) {
    std::function<std::optional<long long>(std::string_view, int)> resolve =
        [this, scope](std::string_view name, int d) {
            return resolveConstIdentInScope(name, d, scope);
        };
    return sema::containsConstDivByZero(e, resolve, 0, nullptr, nullptr,
                                         /*requireProvenZero=*/true);
}

// fix #4188 (§27.8, v0.298): see the declaration comment in
// TypeResolution_impl.hpp. `tr` is a node reachable from a generic alias's
// cached `aliasedType` TypeRef; `subst` maps the alias's OWN generic
// parameter names to the CONCRETE type arguments supplied at a particular
// reference site.
// §15.1 (#953): "an inline array may not be the element of another inline
// array (`[N][M]T`)". Shared text for both the direct-syntax check
// (resolveType's InlineArray case, above) and the alias-substitution
// re-validation (substituteAliasGenericArgs, below) — one spelling, not a
// drifting second copy (LANE_RULES §6).
void Resolver::reportNestedInlineArrayError(SourceLocation loc) {
    ctx_.diagnostics().report(
        Severity::Error, loc,
        "an inline array may not be the element of another "
        "inline array (`[N][M]T`) — multi-dimensional inline "
        "arrays are not admitted (§15.1)");
}

// fix #4212 (Family I1, §14.1 / §27.8, v0.298): thin wrapper over the
// shared `sema::substituteGenericArgs` authority. The unified walker covers
// the same recursive kind set (Named with genericArgs, InlineArray element,
// Function params/return, nullable preservation); the only alias-specific
// behaviour is the §15.1 nested-inline-array re-validation (fix #4280),
// keyed on `validateNestedInlineArrays = true` so the diagnostic still
// reports at the alias reference site, not the alias declaration site.
TypeRef* Resolver::substituteAliasGenericArgs(
        TypeRef* tr,
        const std::unordered_map<std::string_view, TypeRef*>& subst,
        SourceLocation useLoc) {
    return sema::substituteGenericArgs(
        tr,
        sema::SubstArgs{ctx_, subst, useLoc,
                        /*validateNestedInlineArrays=*/true,
                        /*aliasChainParams=*/true});
}

// stdlib §4.2 / spec §14.4 / §3.6 rule 2 (fix #2735; family F12 of the
// imported-symbol seam #3152) — the CROSS-MODULE half of #2713's
// per-instantiation owning-element sweep.
//
// §14.4 "Class-only restriction on owning generics" (v0.306) restricts the
// owning collections' element type to class and interface types, and §3.6
// rule 2 requires the property to be evaluated "at each instantiation, after
// substituting the type arguments ... rejected *at the instantiation site*".
// #2713 satisfies that by recording an `OwningElementSite` while resolving
// THIS compilation's own type bodies. An IMPORTED generic has no AST here at
// all — `ModuleLoader` builds its TypeRefs directly and `Symbol::decl` stays
// null for every imported symbol — so no site was ever recorded for it and
// `checkOwningElementInstantiations()` had nothing to walk; the defining
// module never instantiates the type, so it could not catch it either.
//
// MEASURED on 6f252b1d: a dependency's `public class Holder<T> where T: class`
// carrying `private owned _l: OwningLinkedList<T>` admitted `Holder<string>`
// in the importer with NO diagnostic at any severity, and the program was a
// `heap-use-after-free` (ASan, READ of size 8 in the importing module's
// method) — NOT the merely-wrong-value the issue reported. The mechanism is
// #2713's: codegen's `elementPolicyFor()` falls back to the Value row for a
// runtime-managed element in the owning family, so the collection stores the
// pointer WITHOUT taking a reference while the `owned` argument transfer still
// releases the caller's, leaving a dangling slot. The `OwningDictionary<K, V>`
// value slot and a method RETURN type (`static Make(owned x: T): owned
// OwningLinkedList<T>`, no field at all) reproduce the identical ASan report.
//
// NO NEW MODULE METADATA IS REQUIRED, and this is the point the issue got
// wrong. #3147 closed the byte-identical cross-module gap in the §28.5
// owned-field check by walking `tsym->members` at the instantiation site
// instead of the declaring type's AST: FieldSymbols are populated on BOTH
// sides, and `sema::storageComponentType` reads the local `ast::FieldDecl` and
// the imported `SemaContext::importedMemberType` in ONE place. That same
// channel already carries everything this rule needs — verified by direct
// instrumentation on the repro: the imported `Holder`'s private `_l` is
// present in `tsym->members` with a Named TypeRef whose `headName()` is
// `OwningLinkedList` and whose slot-0 argument is a declaration-less Named
// TypeRef with `importedName == "T"`, exactly the deferred shape the
// declaration-site recorder records locally. Method return types ride the
// sibling `SemaContext::importedReturnType` table, and parameter types the
// named both-sources accessor `formalParamResolvedType` (#3189's family).
//
// Rather than re-decide the rule here, the walk RECORDS an `OwningElementSite`
// keyed to the imported type, so `checkOwningElementInstantiations()` answers
// it with the same `owningElementBadDesc` predicate, the same chained-binding
// worklist, and the same diagnostic text the local path already emits — the
// #2742 discipline (one predicate, many recorders) applied to a new recorder.
//
// RESIDUALS, deliberately left and recorded rather than guessed at:
//   - A local variable inside an IMPORTED generic method's body. Its type is
//     not part of the exported signature surface at all (the body rides
//     `methodBodyText` and is re-parsed in a FRESH SemaContext, whose
//     obligations never reach this Resolver). MEASURED: that shape compiles
//     and runs CORRECTLY — it is a missing rejection, not a memory-safety
//     hole — so closing it is the part that would genuinely need new
//     metadata, and it stays on #2735.
//   - An obligation reached through an imported INTERMEDIATE generic
//     (`class Outer<U>` in the dependency holding an `Inner<U>` that holds the
//     collection). Pass 2's chained-binding worklist re-keys through
//     `instantiations_`, and no instantiation node exists for a member type
//     the loader built rather than `resolveType`.
//   - A field inherited from an imported BASE class: `tsym->members` is this
//     type's own member list.
void Resolver::recordImportedOwningElementObligations(TypeSymbol* tsym,
                                                      const ast::Type* site) {
    if (!tsym || tsym->genericParams.empty()) return;
    // LOCAL types are already covered by the declaration-site recorder in
    // resolveNamed(), which sees their bodies; running this walk for them too
    // would be redundant (Pass 2's `reported` key would collapse the duplicate)
    // but would also widen a well-tested path for no gain. Imported only.
    if (!ctx_.isImported(tsym)) return;
    if (!importedOwningElementScanned_.insert(tsym).second) return;

    // Record `container<... paramName ...>` when `ft` names an owning
    // collection whose OWNED slot is a bare type parameter of `tsym`.
    auto recordIfOwningElementSlot = [&](const TypeRef* ft) {
        if (!ft || ft->kind != TypeRef::Kind::Named) return;
        std::string_view head = ft->headName();
        std::size_t slot = owningCollectionOwnedSlot(head);
        if (slot == static_cast<std::size_t>(-1)) return;
        if (slot >= ft->genericArgs.size()) return;
        const TypeRef* el = ft->genericArgs[slot];
        // Only a DEFERRED element is recordable. A concrete or composite one
        // was already decided at the exporter's own declaration site (and by
        // `owningElementBadDesc` there), and carries no per-instantiation
        // obligation here.
        if (!el || el->kind != TypeRef::Kind::Named || el->declaration) return;
        if (!el->genericArgs.empty()) return;
        std::string_view elName = el->headName();
        if (elName.empty()) return;
        // The name must be one `tsym` itself binds; match against the type's
        // own parameter list and record THAT view, so Pass 2's
        // `genericParams[i]->name == s.paramName` comparison is over storage
        // with the same (loader-owned) lifetime as the symbol it walks.
        for (const Symbol* gp : tsym->genericParams) {
            if (!gp || gp->name != elName) continue;
            owningElementSites_.push_back({head, gp->name, site, tsym});
            return;
        }
    };

    for (const Symbol* mem : tsym->members) {
        // Fields and properties (including auto-property storage): the
        // #3147 channel, via the ONE accessor that consults both sources.
        if (dynamic_cast<const FieldSymbol*>(mem) ||
            dynamic_cast<const PropertySymbol*>(mem)) {
            recordIfOwningElementSlot(storageComponentType(mem, ctx_));
            continue;
        }
        auto* ms = dynamic_cast<const MethodSymbol*>(mem);
        if (!ms) continue;
        // A generic METHOD's own type parameter is NOT this check's subject:
        // its bindings are calls, which `instantiations_` does not record, and
        // a method parameter may legally SHADOW the type's (fix #2742). The
        // per-parameter name match below is against `tsym->genericParams`
        // only, so a shadowing method parameter is rejected by that test for
        // the same reason `nameBoundByCurrentMethod` rejects it locally — but
        // a NON-shadowing method parameter of the same name would not be
        // distinguishable, so skip a generic method's signature outright.
        // That residual is #2736(a), unchanged by this fix.
        if (!ms->genericParams.empty()) continue;
        recordIfOwningElementSlot(ctx_.importedReturnType(ms));
        // §2.8.2 (#2373 / #3194): an IMPORTED member's parameter carries no
        // syntactic `declType` at all — there is no `ast::Type` to attach —
        // and `ModuleLoader::convertParams` stashes the already-resolved
        // TypeRef on `resolvedDeclType` instead. Reading `declType` alone was
        // MEASURED here to make this arm DEAD for every import: an imported
        // `method Take(l: OwningLinkedList<T>)` still admitted `Taker<string>`
        // with the arm present. That is the exact false ACCEPT #2373 and #3194
        // each had to fix at their own site, so ask the named both-sources
        // accessor (`formalParamResolvedType`, sema/Symbol.hpp) rather than
        // hand-inlining the fallback a fourth time.
        for (std::size_t pi = 0; pi < formalParamCount(*ms); ++pi)
            recordIfOwningElementSlot(formalParamResolvedType(*ms, pi));
    }
}

// fix #4582 (§3.6 rule 2, v0.306) — see the declaration comment in
// TypeResolution_impl.hpp. Extracted VERBATIM out of `resolveNamed`'s
// arity-matched tail so the two spellings that instantiate a generic type
// share ONE recorder: `resolveNamed` (every ast::Type position) and
// `recordStaticReceiverInstantiation` (`G<Arg>.M(…)`, which has no ast::Type
// node). `siteType` is that node when there is one and null otherwise;
// `siteKey`/`loc` carry the site identity and location the node used to
// supply. The §14.2 constraint check stays at the call sites: the type-node
// spelling runs `checkGenericConstraints` (which needs the node), the
// static-receiver spelling already runs `checkGenericConstraintsAtExpr`
// (#3160/#4465) from ExprTypecheck, and running both here would double-report.
// fix #11440 (§14.1 / §14.2 / §2.2 / §2.7 rule 2, v0.377) — see the
// declaration comment in TypeResolution_impl.hpp.
//
// THE SITE WORK OF A GENERIC TYPE'S INSTANTIATION, ASKED OF EVERY SPELLING.
//
// §14.2 (v0.377) puts the `where`-constraint check at the instantiation
// site: "The `where` clause restricts the substitutions a type parameter
// accepts ... The diagnostic is at the instantiation site, naming the class
// and the constraint". §2.2's rule and §2.7 rule 2 make a QUALIFIED
// spelling the SAME reference as the BARE one — "a qualified name denotes
// the same entity as the bare one" (§2.7 rule 2) — so the check is asked
// at both spellings, or at neither.
//
// BEFORE THIS, the qualified spellings skipped the site work entirely:
// `resolveNamed`'s module-prefix arm and its import-alias arm RETURNED
// right after building the reference, so `checkGenericConstraints` (the
// §14.2 check) never ran there.
//
// MEASURED (fix #11440, v0.377): with `public class Box<T> where T: IThing`
// in an imported module `Lib`, the importer's `new Lib.Box<int>()` was
// ADMITTED with no diagnostic at any severity, while the very same
// instantiation spelled BARE (`new Box<int>()`, under `import Lib;`) and the
// very same class declared in the importing module were both REFUSED with
// "type argument `int` does not satisfy the constraint `where T: IThing`
// (§14.2)". The same held for the import-ALIAS spelling (`import Lib as L;`
// then `L.Box<int>`) and for the SELF-qualified spelling (a qualified name
// inside the declaring module itself).
//
// THE CHECK IS THE BARE SPELLING'S OWN. `checkGenericConstraints` is the
// §14.2 check the type-node spelling runs — ONE function, asked at every
// spelling, so no second copy of a rule is introduced here.
//
// The RECORDING IS NOT THIS HELPER'S. `recordGenericInstantiation` is fix
// #4582's ONE shared recorder, which the §3.6 rule-2 Pass-2 family reads,
// and it is made by the BARE spelling's own site work (see the tail of
// `resolveNamed`). Fix #11099's follow-up (commit 465579288, ALREADY in
// this tree) records the QUALIFIED spelling's instantiation in the
// module-prefix arm — at the same place this check now runs. This commit
// therefore adds ONLY the §14.2 constraint check there, so the two compose:
// the constraint check and the recording each happen once, and neither
// duplicates the other.
void Resolver::checkInstantiationSite(const ast::Type& t, TypeSymbol* tsym,
                                      const std::vector<TypeRef*>& argRefs,
                                      Scope* scope) {
    // §14.1: a reference supplies EXACTLY the declared number of type
    // arguments. A mismatch is diagnosed by the arity check at the
    // reference's own site, and re-checking a misaligned argument list
    // would only add noise — the BARE spelling's posture, kept here.
    if (!tsym || t.genericArgs.empty() ||
        t.genericArgs.size() != tsym->genericParams.size())
        return;
    // §14.2: the constraint check at the instantiation site.
    checkGenericConstraints(t, tsym, argRefs, scope);
}

void Resolver::recordGenericInstantiation(
    TypeSymbol* tsym, const std::vector<TypeRef*>& argRefs,
    const std::vector<const ast::Type*>& argAsts, const ast::Type* siteType,
    const void* siteKey, SourceLocation loc) {
    // §28.5 (#1107, sweep #9): a generic CLASS with an `owned T` field (T a
    // type parameter) admits T = class/interface only. A `where T: class`
    // constraint over-admits `string` and function types (§14.2), which are
    // runtime-managed (§28.9) and carry no disposal obligation — so binding
    // such a type to the owned field's parameter is a compile error at the
    // instantiation site (paralleling the §14.4 owning-collection element
    // check and the `[N owned]T` rule of spec L1946). Fires for every
    // spelling — typed local / field / parameter / `new` — like §14.4.
    //
    // fix #3147 (§2.8.3 rule 4, v0.252; family F12 of the imported-symbol
    // seam #3152): this walk used to run over the DECLARING type's
    // `ast::TypeDecl` member list. `tsym` here is the type at a USE site, so
    // it is routinely IMPORTED — and `ModuleLoader` never assigns
    // `Symbol::decl` for an imported type, so the whole check was skipped
    // across a module boundary. MEASURED on a0b655e with a real two-module
    // build: `public class HolderO<T> where T: class` carrying
    // `public owned f: T?` in the DEPENDENCY admitted `HolderO<string>` in
    // the importer with NO diagnostic at any severity, while the identical
    // declarations compiled as ONE module produced the §28.5 reject below.
    //
    // The walk is now over `tsym->members` — FieldSymbols, which BOTH sides
    // populate — and the field's declared type comes from
    // `ownedBareTypeParamOfField`, which reads the local `ast::FieldDecl`
    // and the imported `SemaContext::importedMemberType` in ONE place.
    if (tsym->kind == ast::TypeDeclKind::Class) {
        for (const Symbol* mem : tsym->members) {
            auto* fs = dynamic_cast<const FieldSymbol*>(mem);
            if (!fs) continue;
            // The field's type must be a bare type parameter of tsym
            // (`T` or `T?`); a concrete or composite type carries its own
            // §28.5 field check at the declaration.
            std::string_view pn = ownedBareTypeParamOfField(*fs, ctx_);
            if (pn.empty()) continue;
            std::size_t pIdx = tsym->genericParams.size();
            for (std::size_t i = 0; i < tsym->genericParams.size(); ++i)
                if (tsym->genericParams[i] &&
                    tsym->genericParams[i]->name == pn) {
                    pIdx = i;
                    break;
                }
            if (pIdx >= argRefs.size()) continue;
            const TypeRef* arg = argRefs[pIdx];
            const char* badKind = nullptr;
            if (arg && arg->kind == TypeRef::Kind::Primitive &&
                arg->primitive == PrimitiveType::String)
                badKind = "`string`";
            else if (arg && arg->kind == TypeRef::Kind::Function)
                badKind = "a function value";
            if (badKind) {
                ctx_.diagnostics().report(
                    Severity::Error, loc,
                    std::string("`") + std::string(tsym->name) +
                    "` may not be instantiated with " + badKind +
                    " for type parameter `" + std::string(pn) +
                    "`: it is the type of the `owned` field `" +
                    std::string(fs->name) +
                    "`, and only class or interface types may be "
                    "`owned` \xE2\x80\x94 `string` and function values "
                    "are runtime-managed and carry no disposal "
                    "obligation (\xC2\xA7""28.5 / \xC2\xA7""28.9); use a "
                    "class-typed argument.");
            }
        }
    }
    // stdlib §4.2 / spec §14.4 / §3.6 rule 2 (fix #2735; family F12 of the
    // imported-symbol seam #3152): the same cross-module gap #3147 closed
    // for the §28.5 owned-field check, at the §14.4 owning-collection
    // ELEMENT check. An imported generic's obligations are not in
    // `owningElementSites_` because nothing in this compilation ever
    // resolved its body; synthesize them from its reconstructed member
    // surface before the instantiation is recorded just below, so Pass 2
    // sees both halves.
    recordImportedOwningElementObligations(tsym, siteType);
    // §14.2: record this concrete instantiation so a deferred inner
    // obligation owned by `tsym` (recorded while resolving tsym's body)
    // can be re-checked against the binding it supplies here. Recording
    // every well-formed instantiation (not only constrained ones) keeps
    // the final join order-independent: the instantiation site may be
    // visited before tsym's body, so the body's obligations may not yet
    // exist when we get here.
    GenericInstantiation inst;
    inst.type = tsym;
    inst.enclosingType = currentOuterType_;  // body this site sits in
    inst.siteKey = siteKey;
    inst.loc = loc;
    // #2713: record which names the ENCLOSING METHOD binds here, so a
    // chained owning-element obligation re-keying through this site can
    // tell a name bound by the method from one bound by enclosingType.
    inst.methodGenericParams = currentMethodGenericParams_;
    // fix #10892 (§4.19 / §3.6 rule 2, v0.376): the METHOD the site sits in
    // — the §4.19 element chain re-keys an obligation to the method that
    // binds the parameter the substituted element still names.
    inst.enclosingMethod = currentMethodDecl_;
    // fix #10893 (§26.4 / §3.6 rule 2, v0.376): the GENERIC EXTENSION BLOCK
    // the site sits in — §26.4: the block's parameters "count, for this
    // rule, as parameters of each of its members", so a parameter the
    // substituted element still names is bound by the MEMBER.
    inst.extDecl = currentExtensionDecl_;
    inst.argRefs = argRefs;
    inst.argAsts = argAsts;
    instantiations_.push_back(std::move(inst));
}

// stdlib §4.19 / spec §3.6 rule 2 (#9238) — the `FrozenArray<T>`
// element-type restriction at the FACTORY-CALL position.
//
// `FrozenArray<T>.From(…)` spells the type on the `ast::IdentifierExpr`'s
// `typeArgs` — there is no `ast::Type` node on that path, so the TYPE
// position (`resolveNamed`) never sees it. §4.19 (v0.361) restricts the
// element type to "sendable value types and `string`", checked "at
// instantiation per language spec §3.6", with the diagnostic §4.19 quotes.
//
// A USER-declared `class FrozenArray<T>` wins the bare name (§2.2), so the
// built-in's restriction does not apply to it — the scope lookup decides,
// exactly as `recordStaticReceiverInstantiation` does for the same spelling.
void Resolver::checkFrozenArrayFactoryReceiver(const ast::IdentifierExpr& id,
                                               Scope* scope) {
    if (id.name != "FrozenArray") return;
    // The arity rule (§14.1) is `checkExprTypeRefArity`'s business; a
    // wrong count must not produce a SECOND diagnostic here.
    if (id.typeArgs.size() != 1) return;
    // A type of that name in scope is a USER declaration (or an imported
    // one) — the built-in's restriction does not apply to it.
    if (dynamic_cast<TypeSymbol*>(lookupName(id.name, scope))) return;
    const ast::Type* ta = id.typeArgs[0].get();
    if (!ta) return;
    const TypeRef* el = ctx_.resolvedType(*ta);
    if (!el) return;
    switch (frozenArrayElementVerdict(el, ctx_)) {
    case FrozenArrayElement::Ineligible:
        reportFrozenArrayElementRejected(ctx_, id.span.begin, el);
        break;
    case FrozenArrayElement::Undecided:
        // A bare generic parameter: the verdict belongs to the instantiation
        // that binds it (§3.6 rule 2).
        recordFrozenArrayElementSite(el);
        break;
    case FrozenArrayElement::Eligible:
        break;
    }
}

// stdlib §4.19 / spec §3.6 rule 2 (#9238, #10892, #10893, #10894) — the
// recorder for the `FrozenArray<T>` element-type restriction's DEFERRED half.
//
// §4.19 restricts the element type T to "sendable value types and `string`",
// checked "at instantiation" (§3.6). At a DECLARATION site the element type
// may be, or contain, a generic parameter (`FrozenArray<T>`,
// `FrozenArray<Box<T>>` inside `class C<T>`): the element is recorded and
// re-checked at each instantiation of the declaration that binds the
// parameter.
//
// ONE recorder, THREE owners (fix #10892/#10893/#10894, v0.376): the
// enclosing TYPE (a use of a generic type's parameter, in any member body, is
// a requirement of the CONSTRUCTED type — §3.6 rule 2), the enclosing METHOD
// (a use of a generic method's own parameter — §3.6 rule 2, fix #10004), and
// a GENERIC EXTENSION BLOCK's parameter (§26.4: "a generic extension block's
// parameters counted, for this rule, as parameters of each of its members" —
// the obligation is the MEMBER's, checked at each call of the member at the
// block arguments the receiver binds).
//
// The obligation is PUBLISHED on the SemaContext and discharged by ONE pass —
// the ExprTC's, which sees the instantiation sites of a type and of a method
// alike (the Resolver's own type-level pass is gone; the ExprTC pass reads
// the type instantiation sites the Resolver publishes).
//
// §14.1 bars a method parameter that reuses its type's parameter name, so one
// name is never both; a bare name the METHOD binds is still not recorded with
// the type (#2742), so that error brings no second one.
void Resolver::recordFrozenArrayElementSite(const TypeRef* el) {
    if (!el) return;
    // The parameters in scope where the element was written, each with the
    // owner that binds it: the chain's remaining links (§3.6 rule 2's "through
    // any chain of such declarations"). The chain walk reads it to name the
    // owner of a parameter the substituted element still names when the
    // instantiation site's own scope does not bind it.
    std::vector<FrozenArrayScopeParam> scope =
        frozenArrayElementScope(currentMethodDecl_, currentOuterType_,
                                currentExtensionDecl_);
    // The OWNER is the INNERMOST declaration that binds a parameter the
    // element names — the rule is `frozenArrayElementOwner` (the ONE place).
    bool ownerIsType = false;
    const void* owner = frozenArrayElementOwner(
        ctx_, el, currentMethodDecl_, currentOuterType_, currentExtensionDecl_,
        &ownerIsType);
    if (!owner) return;
    ctx_.noteFrozenArrayElement(owner, el, ownerIsType, std::move(scope));
}

// fix #4582 (§3.6 rule 2, v0.306) — the static-member-access receiver half of
// the recorder above. `Fac<string>.Make(…)` parses as a CallExpr whose callee
// is a MemberAccessExpr whose target is an `ast::IdentifierExpr` carrying
// `typeArgs` — there is no `ast::Type` node anywhere on that path, so
// `resolveNamed` is never reached and nothing recorded the instantiation.
// §3.6 rule 2 ("the property is evaluated at EACH instantiation ... rejected
// at the instantiation site") does not distinguish spellings, and §14.4's
// class-only restriction on owning generics is one of the two patterns that
// sentence names, so the record belongs here too.
//
// This is deliberately a RECORD rather than a per-check workaround. #3160 and
// #4465 both reached this same obstacle from the §14.2 side and answered it
// with a temporary `Resolver` (`checkGenericConstraintsAtExpr`), which by
// construction cannot write into the real Resolver's `instantiations_` — and
// `instantiations_` is read by EIGHT independent checks, so one workaround per
// check is how the family acquired its holes. Recording here needs no
// temporary Resolver at all: `resolveTypesInExpr` is already part of the
// `resolveTopDecl` walk, which `Resolver::run` completes before it runs any
// Pass-2 check, so the record is in place for every one of them.
void Resolver::recordStaticReceiverInstantiation(const ast::IdentifierExpr& id,
                                                 Scope* scope) {
    if (id.typeArgs.empty()) return;
    // The spelled name must denote a TYPE. An IdentifierExpr carrying explicit
    // type arguments is either a generic type used as a static-member-access
    // receiver (`Fac<string>.Make(…)`) or a generic METHOD call (`M<int>(…)`);
    // only the first is an instantiation `instantiations_` models at all — a
    // generic method's own bindings are the #2736(a) residual. ExprTypecheck's
    // §14.2 use-site check discriminates with the same `dynamic_cast` (fix
    // #3160), so the two paths agree on which spellings are type receivers.
    // A generic ALIAS receiver is NOT handled here, matching that path.
    auto* tsym = dynamic_cast<TypeSymbol*>(lookupName(id.name, scope));
    if (!tsym) return;
    // Arity mismatch: the same posture as resolveNamed's guard — the mismatch
    // is diagnosed elsewhere and re-checking a misaligned argument list would
    // only add noise.
    if (id.typeArgs.size() != tsym->genericParams.size()) return;
    std::vector<TypeRef*> argRefs;
    std::vector<const ast::Type*> argAsts;
    argRefs.reserve(id.typeArgs.size());
    argAsts.reserve(id.typeArgs.size());
    for (const auto& ta : id.typeArgs) {
        argRefs.push_back(ta ? ctx_.resolvedType(*ta) : nullptr);
        argAsts.push_back(ta.get());
    }
    // No ast::Type node exists for the receiver, so the IdentifierExpr is both
    // the per-site dedup key and the diagnostic anchor. Its span IS stamped
    // (it comes through parseExpression's stampSpan wrap), which is why #3160
    // chose it over the wrapping type path that prints 0:0.
    recordGenericInstantiation(tsym, argRefs, argAsts, /*siteType=*/nullptr,
                               /*siteKey=*/&id, id.span.begin);
}

// fix #7164 (§14.1 / §2.2 / §2.3 / Appendix C.1, v0.343): the §14.1 arity
// rule at an EXPRESSION-position type reference.
//
// THE TYPE POSITION ENFORCES IT, THE EXPRESSION POSITION DID NOT.  The type
// position's check is `resolveNamed`'s "Generic-arity check" (this file):
// it compares the reference's type-argument count with the resolved type's
// declared parameter count and reports "generic-argument count does not
// match type's generic-parameter count".  An EXPRESSION-position type
// reference — `Box<int>.Make(…)`, `var v := Box<int>;` — is an
// `ast::IdentifierExpr` carrying `typeArgs`, NOT an `ast::Type` node, so
// `resolveNamed` was never called for it: the expression pass hand-built the
// instantiated TypeRef (ExprTypecheck_Exprs.cpp's IdentifierExpr arm) and
// never compared the two counts.  A wrong count was therefore accepted
// silently and the program ran — the type position and the expression
// position disagreed about the SAME reference, which is the shape this fixes.
//
// §2.2's arity SELECTION comes FIRST, exactly as `resolveNamed` applies it:
// the reference's type-argument list selects among §2.7 rule 1's candidate
// types ("a reference resolves to the first, in that rule's order, whose
// arity its type-argument list fixes").  So a reference whose arity matches a
// DIFFERENT candidate — an imported type of the same name at that arity, or a
// §2.3 always-available built-in at that arity — denotes THAT candidate, and
// the §14.1 arity rule is checked against it, not against the bare-name scope
// entry this lookup found.  A reference whose arity matches no candidate is
// the arity error.  The two tables consulted here (`importedByArity_` and
// `builtinTypeArity`) are the SAME two `resolveNamed` applies the selection
// with, so the two positions cannot drift apart.
//
// The diagnostic TEXT is the type position's text, verbatim: one rule, one
// message.  A second wording for the same rule would make the same defect
// read two ways depending on which position it was written in.
void Resolver::checkExprTypeRefArity(const ast::IdentifierExpr& id,
                                     Scope* scope) {
    if (id.typeArgs.empty()) return;
    const std::size_t refArity = id.typeArgs.size();
    // §2.7 rule 1: the head name must denote a TYPE.  A name that resolves
    // to something else (a local, a parameter, a method) is §22.12's rule —
    // "a name that resolves to a non-generic entity after a
    // syntactically-successful generic reading is an ordinary error at that
    // name" — which is a DIFFERENT rule and is not this one.
    Symbol* sym = lookupName(id.name, scope);
    if (auto* aliasSym = dynamic_cast<TypeAliasSymbol*>(sym)) {
        // §14.1 (v0.343): "… and the same holds for a generic type alias".
        // The TYPE position enforces the alias's arity — `resolveNamed`'s
        // alias arm reports "generic-argument count does not match type
        // alias `X`'s generic-parameter count (§27.8)" — so the expression
        // position must enforce the SAME count with the SAME wording.  The
        // alias's declared count is its OWN parameter count (an alias's
        // arity is its own; §27.8's alias-transparency does not change it).
        // An alias whose AST declaration is not here (an IMPORTED alias)
        // has no declared count to compare against, exactly as in the type
        // position, whose alias arm is likewise gated on the declaration.
        const auto* aliasDecl =
            dynamic_cast<const ast::TypeAlias*>(aliasSym->decl);
        if (!aliasDecl) return;
        if (refArity != aliasDecl->genericParams.size()) {
            ctx_.diagnostics().report(
                Severity::Error, id.span.begin,
                "generic-argument count does not match type alias `" +
                    std::string(aliasDecl->name) +
                    "`'s generic-parameter count (\xC2\xA7""27.8)");
        }
        return;
    }
    auto* tsym = dynamic_cast<TypeSymbol*>(sym);
    if (!tsym) {
        // No type of that name in scope.  The name is then either a §2.3
        // always-available built-in (whose arity Slice S24 owns, and which the
        // expression position has no type reference of its own to
        // instantiate) or not a type at all.  Neither is §14.1's arity rule
        // applied to a user type, so there is nothing to check here.
        return;
    }
    if (tsym->genericParams.size() == refArity) return;  // the rule holds
    // §2.2 arity selection — the same candidates `resolveNamed` consults
    // (see the comment above).  A candidate of the reference's arity means
    // the reference denotes THAT type, not the one the bare-name lookup
    // found, so the arity rule is not violated here: this reference belongs
    // to the type position's selection, not to this check.
    //
    // fix #7578 (§2.2 / §2.8.3 rule 3, v0.361): the MODULE'S OWN
    // declarations are §2.7 rule 1's FIRST candidate set ("the current
    // module's declarations"), and the scope lookup above sees only ONE
    // symbol per name (`Scope::names`) — so with two same-named module types
    // of DIFFERENT arities (the prelude's `choice Result<T, E>` (arity 2)
    // beside a user's `class Result<T>` (arity 1), which #7578's injection
    // fix makes possible) the lookup found the user's and the prelude's was
    // invisible. §2.2's arity rule reaches it: the reference's type-argument
    // list fixes the arity, and §2.8.3 rule 3 makes the arity part of a
    // type's identity, so `Result<int, string>` denotes the prelude's
    // `Result<T, E>` and is not an arity error.
    if (ctx_.module()) {
        if (TypeSymbol* sel = selectModuleTypeByArity(
                ctx_.module()->children, id.name, refArity)) {
            if (sel->genericArity == refArity) return;
        }
    }
    {
        auto it = importedByArity_.find(
            std::make_pair(std::string(id.name), refArity));
        if (it != importedByArity_.end() && it->second) return;
        const int builtinAr = builtinTypeArity(id.name);
        if (builtinAr != kNotBuiltin) {
            // fix #7084's sentinel: the `Task` family is available at arity 0
            // AND 1 (§2.3 Row 5), so the comparison is the one Slice S24
            // makes, not a plain equality against the table's negative value.
            const bool ok = (builtinAr == kBuiltinTaskLike)
                                ? (refArity == 0 || refArity == 1)
                                : (refArity == static_cast<std::size_t>(builtinAr));
            if (ok) return;
        }
    }
    // §14.1 / Appendix C.1: every type reference supplies exactly the
    // declared number of type arguments.  "Bezel has no raw and no open
    // generic type reference" — a reference that supplies a different number
    // than the type declares is an error, and the type position already
    // says so with this text.
    ctx_.diagnostics().report(Severity::Error, id.span.begin,
                               "generic-argument count does not match type's "
                               "generic-parameter count");
}

// fix #7013 (§2.2, §11.6, v0.340): §2.2's arity selection, for a reference
// that fixes arity 0 — a chain HEAD, which §11.6 calls "a bare enclosing
// segment" ("A bare enclosing segment fixes arity 0").
//
// §2.2's collision AND shadowing rules compare names "together with their
// generic arity", and its arity rule is "Arity selects among the types rule 1
// of §2.7 finds for an identifier: a reference resolves to the first, in that
// rule's order, whose arity its type-argument list fixes". So a current
// module's `C<T>` (arity 1) does NOT shadow an imported `C` (arity 0): the two
// are "two names, neither colliding with nor shadowing the other" (§2.2's own
// `Counter` / `Counter<K>` example, whose usable spellings are `Counter.Bump()`
// — a chain head — and `Counter<string>`). A head that fixes arity 0 therefore
// selects the imported arity-0 `C`, and §11.6's "In a type position, therefore,
// no name passes through a generic enclosing type" is satisfied because the
// selected `C` is NOT generic.
//
// The candidate set is rule 1's, in rule 1's order, with the arity filter
// applied to each candidate in turn:
//
//   * the SCOPE chain first (local scope, then the enclosing type's
//     accessible members, then the current module's declarations) — a
//     candidate whose arity does not match is SKIPPED, not fatal, because
//     §2.2's rule is "the first, in that rule's order, whose arity its
//     type-argument list fixes". That walk needs `Scope`, which is private
//     to `Resolver`, so it lives at the call site;
//   * then the IMPORTED names, which this helper looks up. The import loop
//     in TypeResolution.cpp keys its current-module shadowing test on the
//     BARE name (`if (localNames.count(std::string_view(t->name))) continue;`),
//     so it skips the imported arity-0 `C` before recording it in
//     `importedByArity_` — the table the #5172 arity redirect consults — and
//     the scope chain therefore never holds it. This lookup reaches the
//     module's exported-type list directly (`ctx_.importedTypesOf(dotted)`,
//     the same list that loop walks), restricted to the modules THIS FILE
//     imported (`sourceImports_`).
//
// Returns the unique imported type of that (name, arity), or null. When two
// or more DISTINCT imported modules export that pair — §2.2's collision, which
// the caller reports — `*ambiguousModules` receives the ORIGIN modules' names.
//
// fix #7083 (§2.2, v0.343): §2.2 requires the collision diagnostic to cite
// BOTH ORIGINS ("When two imported modules export the same public name, the
// bare name is ambiguous: using it unqualified is a compile error citing both
// origins"), so the module names are collected here rather than dropped.
//
// DETERMINISM. `sourceImports_` is an `unordered_set`, so the order in which
// its members are visited is not the order they were imported in, and it is
// not a property to rely on for a diagnostic's TEXT: the names are SORTED
// before they are handed to the caller, so the message is byte-identical from
// run to run however the set happens to be laid out.
static TypeSymbol* selectImportedTypeByArity(
    SemaContext& ctx, const std::unordered_set<std::string>& sourceImports,
    std::string_view name, std::size_t arity,
    std::vector<std::string>* ambiguousModules) {
    if (ambiguousModules) ambiguousModules->clear();
    TypeSymbol* found = nullptr;
    std::vector<std::string> modules;
    for (const std::string& mod : sourceImports) {
        const auto* exported = ctx.importedTypesOf(mod);
        if (!exported) continue;
        for (TypeSymbol* t : *exported) {
            if (!t || t->name != name) continue;
            if (t->genericParams.size() != arity) continue;
            // §2.3 Row 10 / #5140: an always-available name and an imported
            // public of the same identifier are ambiguous in bare use, and
            // the (identifier, arity) keying for the always-available set is
            // an OPEN question there (#5140's HOLD). This lookup stays out of
            // that set rather than deciding it.
            if (isAlwaysAvailableBareName(t->name)) continue;
            if (!found) found = t;
            // The same module may list the pair twice (a duplicate export);
            // it is ONE origin, so it is recorded once.
            if (std::find(modules.begin(), modules.end(), mod) == modules.end())
                modules.push_back(mod);
        }
    }
    // §2.2 collision: two (or more) DISTINCT imported modules export this
    // (name, arity), so the bare name has no unique referent.
    if (modules.size() >= 2) {
        if (ambiguousModules) {
            std::sort(modules.begin(), modules.end());
            *ambiguousModules = modules;
        }
        return nullptr;
    }
    return found;
}

// fix #7083 (§2.2, v0.343): the origin modules of a §2.2 collision, as the
// diagnostic's list: "`LA` and `LB`", or "`LA`, `LB` and `LC`". The names are
// already sorted by the caller, so the text does not depend on the order the
// imports were visited in.
static std::string citeOriginModules(const std::vector<std::string>& modules) {
    std::string out;
    for (std::size_t i = 0; i < modules.size(); ++i) {
        if (i) out += i + 1 == modules.size() ? " and " : ", ";
        out += "`" + modules[i] + "`";
    }
    return out;
}

// fix #6965 review (§11.6, §2.2, Appendix C.1, v0.340): a dotted type name
// passes THROUGH the segment that names `enclosing` to reach `part`. That
// segment carries no type arguments (A.5's `TypeNoNullable ::= QualifiedName
// GenericArgs?` admits them after the last segment only), and §11.6 says "A
// bare enclosing segment fixes arity 0 (§2.2, §14.1), so `Tree.Node<int>` at
// a generic-only `Tree` is Appendix C.1's arity error ... In a type position,
// therefore, no name passes through a generic enclosing type". So when
// `enclosing` is generic the reference is C.1's arity error, reported here
// with C.1's arity text. The walks used to descend into the nested type
// without looking at the enclosing segment's arity, which accepted
// `new C.N()` / `var n: C.N` for a generic `C`. Returns true when it
// reported. Only TYPE positions reach this (resolveNamed); a static-member
// chain head (`C<int>.Make()`, §22.12) is an expression and never does.
static bool reportGenericEnclosingSegment(DiagnosticEngine& diags,
                                          const ast::Type& t,
                                          const TypeSymbol* enclosing,
                                          std::string_view part) {
    if (!enclosing || enclosing->genericParams.empty()) return false;
    const std::string enc(enclosing->name);
    const std::size_t n = enclosing->genericParams.size();
    diags.report(
        Severity::Error, t.span.begin,
        "generic-argument count does not match type's generic-parameter "
        "count: `" + enc + "` declares " + std::to_string(n) +
            (n == 1 ? " type parameter" : " type parameters") +
            ", and the bare enclosing segment in `" + enc + "." +
            std::string(part) +
            "` supplies none, so no type name passes through it; a type "
            "nested in a generic type is named by its bare name `" +
            std::string(part) +
            "` inside that type's bodies, and reached elsewhere through a "
            "static member (`" + enc +
            "<...>.Make()`) or a local declared without a type annotation "
            "(\xc2\xa7""11.6, Appendix C.1, v0.340)");
    return true;
}

// fix #7085 (§2.7 warning row, v0.343): the chain-head warning row's FIRST
// half — "chain head resolves to a type while a same-named accessible member
// exists — warn, *unless* the member's declared type is the resolved type (or
// an instantiation of the resolved generic)".
//
// Extracted from `warnChainHeadTypeShadows` (the VALUE path's site, called
// from ExprTypecheck_Exprs.cpp) so the TYPE path (this file's `resolveNamed`)
// and the VALUE path emit ONE rule's text: §2.7's warning row is one rule
// with two positions, and two texts would let the two sites drift apart.
//
// The CARVE-OUT is the rule's own: the member's declared type must not BE
// the resolved type. For a NESTED TYPE the member's declared type is the
// type itself, so the carve-out holds exactly when the nested type IS the
// resolved type — the case where nothing is shadowed and no warning is
// wanted. `storageComponentType` answers the question for the member kinds
// it covers (a field, a property); a nested type has no storage component,
// so its own type is read here.
//
// The REMEDY differs by POSITION, and the VALUE position's text stays
// byte-identical to its pre-#7085 text:
//
//   * VALUE position (the `warnChainHeadTypeShadows` site, called from
//     ExprTypecheck_Exprs.cpp): the shadowed member is a VALUE member (a
//     field, a property, a method, a const, an event) and `this.<X>`
//     reaches it — §2.7's own example is `this.Data.W()`.
//
//   * TYPE position (this file's `resolveNamed`): the shadowed member is
//     always a NESTED TYPE — a type body scope registers only the type's
//     generic parameters and its nested types (`resolveTypeDecl`'s
//     §11.3/#482 loop and the §21.10 local-type arm), never a value member
//     — and `this.C` does not even PARSE in a type position (MEASURED:
//     "expected type name"). §2.7's remedy for a shadowed member is "the
//     enclosing type's name for statics", which for a nested type is
//     `Outer.C` — the spelling that reaches it (MEASURED: `Outer.C.N`
//     compiles and prints the nested type's value).
enum class ChainHeadWarningPosition { Value, Type };

static void warnChainHeadMemberShadowedByType(
    SemaContext& ctx, std::string_view headName,
    const TypeSymbol* resolvedType, const Symbol* shadowedEnclosingMember,
    SourceLocation loc, ChainHeadWarningPosition position) {
    if (!shadowedEnclosingMember || !resolvedType) return;
    const TypeRef* memberType =
        storageComponentType(shadowedEnclosingMember, ctx);
    bool carveOut = false;
    if (memberType && memberType->kind == TypeRef::Kind::Named &&
        memberType->declaration == resolvedType) {
        carveOut = true;
    }
    // §2.7 generic carve-out: the member's declared type is an
    // instantiation of the resolved generic (e.g. `property Buffer:
    // Buffer<int>` with resolved type `Buffer`).
    if (!carveOut && memberType && memberType->kind == TypeRef::Kind::Named &&
        memberType->declaration == resolvedType &&
        !resolvedType->genericParams.empty()) {
        carveOut = true;
    }
    // fix #7085: a NESTED TYPE member declares no storage component, so the
    // carve-out above cannot see it; its declared type is the type itself.
    const TypeSymbol* memberTypeSym = nullptr;
    if (const auto* nts =
            dynamic_cast<const NestedTypeSymbol*>(shadowedEnclosingMember))
        memberTypeSym = nts->type;
    else if (const auto* ts =
                 dynamic_cast<const TypeSymbol*>(shadowedEnclosingMember))
        memberTypeSym = ts;
    if (!carveOut && memberTypeSym && memberTypeSym == resolvedType)
        carveOut = true;
    if (carveOut) return;
    if (position == ChainHeadWarningPosition::Type) {
        // fix #7085 (round 2): the TYPE position's shadowed member is a
        // NESTED TYPE, and `this.<X>` does not parse in a type position —
        // §2.7's remedy is "the enclosing type's name for statics", which
        // for a nested type is `<EnclosingType>.<X>`.
        //
        // fix #7085 (round 3): that qualified spelling EXISTS only when the
        // DECLARING type is not generic. §11.6 — "In a type position,
        // therefore, no name passes through a generic enclosing type" — and
        // A.5 (a type-argument list attaches to the END of a qualified type
        // name) forbid every qualified form of a nested type under a
        // generic enclosing type: MEASURED, `Outer.C` is the §11.6 /
        // Appendix C.1 arity error ("the bare enclosing segment in
        // `Outer.C` supplies none") and `Outer<int>.C` is A.5's parse error.
        // ⇒ The warning must not offer a spelling that does not compile;
        // in that case it says what §11.6 says the reachability IS (the
        // coordinator's interim ruling on #7121 — the warning still fires,
        // because §2.7's warning row says warn and "the type wins for chain
        // purposes" is useful information).
        //
        // MEASURED, the qualified spelling `Owner.Member` compiles when
        // the DECLARING type is non-generic AND the NESTED type is
        // non-generic: for a module-level declaring type, one nested in
        // another type, one nested inside a generic type, a LOCAL type
        // (§21.10), and one whose nested type is private or protected; and
        // for a non-generic type BELOW a generic one (§11.6's "reaches a
        // non-generic type enclosing it below the generic one").
        //
        // fix #7085 (round 5): the spelling's EXISTENCE is decided by
        // ARITY — the resolution rule §2.2 states ("a reference resolves
        // to the first, in that rule's order, whose arity its type-argument
        // list fixes") and §14.1 states ("Every such reference supplies
        // exactly the declared number of type arguments"):
        //
        //   * the reference's type-argument list attaches to the LAST
        //     segment (A.5), so the spelling `Owner.Member` carries NO
        //     arguments at all — the head's arity is fixed at 0 by §11.6
        //     ("A bare enclosing segment fixes arity 0") and the member's
        //     by the empty list;
        //   * ⇒ the spelling RESOLVES to the nested type iff the
        //     DECLARING type's arity is 0 AND the NESTED type's arity is
        //     0; otherwise the reference is Appendix C.1's arity error.
        //
        // The TEXT is read off the SAME two arities, so a sentence in the
        // warning cannot claim a spelling the rule above rejects, nor deny
        // one it admits — the defect class round 3 and round 4 both fell
        // into (round 4's generic-nested text asserted "no qualified
        // spelling reaches it in a type position" while `Outer.C<int>`
        // reaches it: MEASURED rc 0, stdout "6").
        //
        // MEASURED — kind × genericity × position, every candidate
        // spelling's rc and stdout (`4` = the module-level (shadowing)
        // type, `6` = the declaring type's nested type, `5` / `7` = their
        // static members):
        //
        //   declaring type non-generic / nested type non-generic
        //     `Outer.C`             rc 0, "6"  (the remedy)
        //     `Outer.C.N`           rc 0, "6"
        //     bare `C`              rc 0, "6"
        //   declaring type non-generic / nested type generic
        //     `Outer.C`             rc 1  (Appendix C.1's arity error)
        //     `Outer.C<...>`        rc 0, "6"  (the nested TYPE itself)
        //     `Outer.C<...>.N`      rc 1  (A.5)
        //     `Outer.C<...>.Make()` rc 0, "7"  (the nested type's OWN
        //       type-argument list supplies its argument, and the declaring
        //       type is not generic, so the reference is not raw — the
        //       static member of the instantiated nested type)
        //     bare `C`              rc 1  (Appendix C.1's arity error)
        //     bare `C<...>`         rc 0, "6"
        //     bare `C<...>.N`       rc 1  (A.5)
        //   declaring type generic / nested type non-generic
        //     `Outer.C`             rc 1  (§11.6's arity error)
        //     `Outer<int>.C`        rc 1  (A.5)
        //     bare `C`              rc 0, "6"
        //     `Outer<int>.C.Make()` rc 0, "7"  (a static member — the ONE
        //       qualified route that is spec-legal here: the chain head
        //       supplies the ENCLOSING type's arguments, and the nested
        //       type is not generic, so the reference is not raw)
        //   declaring type generic / nested type generic
        //     `Outer.C`             rc 1  (§11.6's arity error)
        //     `Outer.C<...>`        rc 1  (§11.6's arity error)
        //     `Outer<int>.C`        rc 1  (A.5)
        //     `Outer<int>.C<...>`   rc 1  (A.5)
        //     bare `C<...>`         rc 0, "6"
        //     `Outer<int>.C.Make()` rc 0, "7" — but ONLY through a
        //       PRE-EXISTING arity gap in the chain-head receiver path
        //       (the enclosing segment's arguments are not checked there),
        //       and the reference is RAW (§14.1: "Bezel has no raw and no
        //       open generic type reference") ⇒ it must not be advised.
        //
        // RE-MEASURED on the tree that carries the #7135 pick (`c9c5b24c8e`):
        // the whole 78-probe enumeration was re-run and diffed against the
        // round-5 results. EXACTLY ONE row above moved, and it moved because
        // #7135 added the `.`-successor commit at a DOTTED SEGMENT (§22.12,
        // v0.343): `Outer.C<...>` used to leave its `<...>` to the
        // relational-operator parser, so `Outer.C<...>.Make()` failed with
        // "expected expression" — a PARSE error, which is what this row
        // said before — and it now parses as an instantiated nested type,
        // whose type arguments are applied (§11.6), so the reference is
        // fully instantiated and the call is admitted.
        //
        // THREE other probes moved with it, and this table does not list
        // those spellings, so they are recorded here rather than left
        // silent: `Outer<int>.C<...>.Make()` in an EXPRESSION position is
        // now rc 0, "7" (in BOTH the generic-declaring and the
        // non-generic-declaring cell — the second of those is accepted only
        // through the same chain-head arity gap the grid above records), and
        // `Local.C<...>.Make()` is now rc 0, "7" (a LOCAL declaring type
        // takes the non-generic rows above, so this follows the row above).
        //
        // A LOCAL declaring type is never generic (§21.10: "The
        // `GenericParams?` slot must be empty (v1) — a local type declares
        // no type parameters of its own"), so it takes the non-generic
        // rows above with the local type's own name: `Local.C` (rc 0,
        // "6"), `Local.C<...>` (rc 0, "6"), `Local.C<...>.N` (rc 1, A.5),
        // `Local.C<...>.Make()` (rc 0, "7").
        const auto* nts =
            dynamic_cast<const NestedTypeSymbol*>(shadowedEnclosingMember);
        const TypeSymbol* owner = nts ? nts->parent : nullptr;
        const TypeSymbol* nested = nts ? nts->type : nullptr;
        const bool ownerGeneric =
            owner && !owner->genericParams.empty();
        const bool nestedGeneric =
            nested && !nested->genericParams.empty();
        const std::string head(headName);
        const std::string ownerName =
            (owner && !owner->name.empty()) ? std::string(owner->name) : head;
        const std::string prefix =
            std::string("warning: chain head `") + head +
            "` resolves to type `" + std::string(resolvedType->name) +
            "` while the enclosing type declares a same-named nested "
            "type — the type wins for chain purposes; ";
        if (!ownerGeneric && !nestedGeneric) {
            // The qualified spelling EXISTS (neither segment's arity is
            // non-zero) — MEASURED: it compiles in every such case.
            ctx.diagnostics().report(
                Severity::Warning, loc,
                prefix + "qualify with `" + ownerName + "." + head +
                    "` to reach the nested type (\xC2\xA7""2.7)");
        } else if (ownerGeneric && !nestedGeneric) {
            ctx.diagnostics().report(
                Severity::Warning, loc,
                prefix + "the enclosing type `" + ownerName +
                    "` is generic, so its nested type has no qualified "
                    "spelling: \xC2\xA7""11.6 names it by its bare name "
                    "inside that type's bodies — where a bare type name "
                    "reaches it, though this chain head takes the shadowing "
                    "type — and reaches it elsewhere through a static member "
                    "or a local declared without a type annotation "
                    "(\xC2\xA7""2.7, \xC2\xA7""11.6)");
        } else if (!ownerGeneric && nestedGeneric) {
            // The nested type is generic: the qualified spelling carries
            // no arguments, so it is Appendix C.1's arity error — but the
            // spelling WITH the nested type's own arguments reaches the
            // TYPE (A.5 admits a type-argument list at the end of a
            // qualified type name), and no qualified spelling can then
            // name one of its members. MEASURED: `Outer.C<...>` ⇒ rc 0,
            // "6"; `Outer.C<...>.N` ⇒ rc 1 (A.5).
            ctx.diagnostics().report(
                Severity::Warning, loc,
                prefix + "the nested type is generic, so `" + ownerName +
                    "." + head +
                    "` names it without its arguments — every reference "
                    "supplies exactly the declared number of type arguments "
                    "(\xC2\xA7""14.1) — while `" + ownerName + "." + head +
                    "<...>` reaches the nested type itself (a type-argument "
                    "list attaches to the end of a qualified type name, "
                    "Appendix A.5); no qualified spelling can then name one "
                    "of its members, and inside the declaring type's bodies "
                    "the bare name with its own arguments reaches the type "
                    "(\xC2\xA7""2.2, \xC2\xA7""2.7, \xC2\xA7""11.6)");
        } else {
            // BOTH segments carry arity: the enclosing type's forbids every
            // qualified form in a type position (§11.6), and the nested
            // type's forbids a bare reference (§14.1) — so no qualified
            // spelling reaches the type at all, and the only route is the
            // bare name with its own arguments inside the declaring type's
            // bodies (§2.7's enclosing-type lookup). MEASURED: `Outer.C` and
            // `Outer.C<...>` ⇒ rc 1 (§11.6); `Outer<int>.C` and
            // `Outer<int>.C<...>` ⇒ rc 1 (A.5); bare `C<...>` ⇒ rc 0, "6".
            ctx.diagnostics().report(
                Severity::Warning, loc,
                prefix + "the enclosing type `" + ownerName +
                    "` is generic, so its nested type has no qualified "
                    "spelling: \xC2\xA7""11.6 names it by its bare name "
                    "inside that type's bodies — where a bare type name "
                    "reaches it, though this chain head takes the shadowing "
                    "type — and the nested type is generic, so that bare "
                    "name must carry its own arguments (a bare reference "
                    "fixes arity 0, \xC2\xA7""14.1); no qualified spelling "
                    "can carry those arguments and then name one of its "
                    "members (a type-argument list attaches to the end of a "
                    "qualified type name, Appendix A.5) "
                    "(\xC2\xA7""2.2, \xC2\xA7""2.7, \xC2\xA7""11.6)");
        }
        return;
    }
    std::string memberKind = "member";
    if (dynamic_cast<const FieldSymbol*>(shadowedEnclosingMember))
        memberKind = "field";
    else if (dynamic_cast<const PropertySymbol*>(shadowedEnclosingMember))
        memberKind = "property";
    else if (dynamic_cast<const MethodSymbol*>(shadowedEnclosingMember))
        memberKind = "method";
    else if (dynamic_cast<const ConstMemberSymbol*>(shadowedEnclosingMember))
        memberKind = "const";
    else if (dynamic_cast<const EventSymbol*>(shadowedEnclosingMember))
        memberKind = "event";
    ctx.diagnostics().report(
        Severity::Warning, loc,
        std::string("warning: chain head `") + std::string(headName) +
            "` resolves to type `" + std::string(resolvedType->name) +
            "` while the enclosing type declares a same-named " + memberKind +
            " — the type wins for chain purposes; qualify with `this." +
            std::string(headName) + "` to reach the " + memberKind +
            " (\xC2\xA7""2.7)");
}

void Resolver::resolveNamed(const ast::Type& t, Scope* scope, TypeRef& ref) {
    if (!t.name || t.name->parts.empty()) {
        ref.kind = TypeRef::Kind::Error;
        return;
    }
    // fix #8213 (§27.8, v0.355): the resolver's answer to "does this spelling
    // name a type parameter?" is the record every later reader consults, and
    // it is TRI-STATE (see TypeRef.hpp). Default it to "the resolver resolved
    // this spelling and it is NOT a type parameter"; the type-parameter-marker
    // path below flips it to `Param`. A TypeRef the resolver never resolved
    // (module metadata, a later pass's synthesised ref) keeps `Unknown` and
    // its readers fall back to the name test.
    ref.typeParam = TypeRef::TypeParamBinding::NotParam;
    std::string_view first = t.name->parts.front();
    // fix #4698 (§2.2, v0.313; §2.7 rule 1): `Alias.Builtin` where `Alias` is
    // an unshadowed import alias of the module that declares the compiler-
    // built-in `Builtin` (`Th.CancellationTokenSource` under `import
    // System.Threading as Th;`). Built-ins are not in their module's exported
    // TypeSymbol list, so the alias arm below would reject the name; the
    // qualifier adds nothing ("an additional qualifier, not a rename"), so
    // drop it and resolve the bare name. Idempotent across re-resolution.
    if (t.name->parts.size() >= 2 && !importAliases_.empty()) {
        auto aliasIt = importAliases_.find(std::string(first));
        // §2.7 rule 1 / §2.3: an always-available bare name outranks a
        // same-named alias (the alias is unreachable).
        if (aliasIt != importAliases_.end() && !lookupName(first, scope) &&
            !isAlwaysAvailableBareName(first)) {
            bool isGenericMarker = false;
            for (Scope* s = scope; s; s = s->parent)
                if (s->names.count(first)) { isGenericMarker = true; break; }
            const std::string& modName = aliasIt->second;
            std::string_view cand = t.name->parts[1];
            bool exportedByModule = false;
            if (const auto* exported = ctx_.importedTypesOf(modName))
                for (TypeSymbol* ts : *exported)
                    if (ts->name == cand) { exportedByModule = true; break; }
            if (!isGenericMarker && !exportedByModule &&
                common::builtinTypeHomeModuleOf(cand) == modName) {
                t.name->parts.erase(t.name->parts.begin());
                first = t.name->parts.front();
                // The qualifier is gone from the AST; remember it so this
                // (and any re-resolution) bypasses scope lookup below.
                const_cast<ast::Type&>(t).aliasQualifiedBuiltin = true;
            }
        }
    }
    // fix #6040 (§2.3, v0.338 L161; §2.7 rule 2): a built-in name reached by its
    // HOME module's qualified name (`System.Exception`, `System.Text.StringBuilder`)
    // resolves to the bare built-in when that module is in scope: either an
    // auto-imported module (§2.3's "Auto-imported module" rows, needs no import),
    // or a module this file imports (`import System.Threading;` then
    // `System.Threading.CancellationToken`, §2.3 "`System.Threading.Task` under
    // `import System.Threading;`"). Any other qualifier keeps falling through to
    // the unresolved-name diagnostic: a wrong name (`Foo.Exception`), a module the
    // file does not import (`System.Threading.CancellationToken` with no import),
    // and a user declaration named `System` (lookupName, §2.7 rule 1).
    if (t.name->parts.size() >= 2 && !t.aliasQualifiedBuiltin &&
        importAliases_.find(std::string(first)) == importAliases_.end() &&
        !lookupName(first, scope)) {
        bool isGenericMarker = false;
        for (Scope* s = scope; s; s = s->parent)
            if (s->names.count(first)) { isGenericMarker = true; break; }
        std::string prefix;
        for (std::size_t k = 0; k + 1 < t.name->parts.size(); ++k) {
            if (k > 0) prefix += '.';
            prefix += std::string(t.name->parts[k]);
        }
        const std::string_view last = t.name->parts.back();
        // §2.3 auto-imported module rows (common::isAutoImportedModulePath).
        const bool autoImported =
            common::isAutoImportedModulePath(prefix) &&
            isAlwaysAvailableBareName(last);
        const bool explicitlyImported = sourceImports_.count(prefix) != 0;
        if (!isGenericMarker && (autoImported || explicitlyImported) &&
            common::builtinTypeHomeModuleOf(last) == prefix) {
            t.name->parts.erase(t.name->parts.begin(),
                                t.name->parts.end() - 1);
            first = t.name->parts.front();
            // Same bookkeeping as #4698: the qualifier is gone from the AST.
            const_cast<ast::Type&>(t).aliasQualifiedBuiltin = true;
        }
    }
    // fix #4698: an alias-qualified built-in names the built-in by qualifier;
    // a type parameter, module type or imported type of the same bare name
    // must not capture it (§2.2 "the import stays reachable by qualifier").
    const bool qualifiedBuiltin = t.aliasQualifiedBuiltin;
    // fix #7992 (§8.1, §2.2, v0.350): does the scope chain bind `name` to a
    // TYPE DECLARATION — a class / record / enum / interface / choice, a
    // nested type, or a type alias — rather than to a local, a parameter or a
    // generic-parameter marker? §2.7 rule 1's order, walked exactly the way
    // `lookupBareTypeName` walks it, so the answer is the SAME candidate the
    // ordinary resolution path below would bind. A generic-parameter marker
    // (`nullptr`) and a non-type symbol are NOT declarations of a type.
    //
    // §8.1, in its own words: "User code cannot redeclare or replace
    // `Object`. The ban is on a user module-level type declaration — a
    // class, record, enum, interface, choice or type alias — named `Object`
    // with no type parameters, in any user module and at any visibility.
    // Every other declaration of the name is ordinary: a generic `Object<T>`
    // is a different name (§2.2)". So a declaration of the name at arity > 0
    // is a USER type, and §2.2's arity rule — "names are compared together
    // with their generic arity ... a reference resolves to the first, in that
    // rule's order, whose arity its type-argument list fixes" — selects it
    // over the root `Object` (arity 0) for a reference that SUPPLIES type
    // arguments.
    auto bindsTypeDeclaration = [&](std::string_view name) -> bool {
        TypeSymbol* stoppedAt = nullptr;
        Symbol* cand = lookupBareTypeName(name, scope, &stoppedAt, &t);
        // §2.7's stop: an enclosing type's member of that name blocks the
        // bare name entirely — the ordinary path reports that shape, not a
        // type binding, so it is not a declaration of the name here either.
        if (stoppedAt) return false;
        if (!cand) return false;  // a generic-parameter marker, or nothing
        if (dynamic_cast<TypeSymbol*>(cand)) return true;
        if (auto* nts = dynamic_cast<NestedTypeSymbol*>(cand))
            return nts->type != nullptr;
        if (dynamic_cast<TypeAliasSymbol*>(cand)) return true;
        return false;
    };
    // fix #8008 (§8.1, §2.7, §2.3, v0.350): §8.1's SHADOWING RULE — "a
    // nested type or a type parameter named `Object` shadows the root under
    // §2.7 as any declaration shadows an always-available name, and
    // `System.Object` still reaches it". §2.3's "Core types" row says the
    // same of the always-available name: "a nested type or type parameter
    // named `Object` shadows it, and `System.Object` still reaches it".
    //
    // TWO declarations shadow the root: a TYPE PARAMETER and a NESTED TYPE.
    // Neither did, because the bare-name primitive arm below claims the root
    // BEFORE the scope chain is walked — so a type parameter named `Object`
    // and a nested type named `Object` never got the chance to shadow it.
    //
    // The scope chain is asked exactly what the ordinary path below asks it,
    // through `lookupBareTypeName` — the same function, the same scope, the
    // same reference node — so the answer is the SAME candidate the ordinary
    // resolution path would bind:
    //   * a NESTED TYPE is a `NestedTypeSymbol` (declared or inherited);
    //   * a TYPE PARAMETER is the generic-parameter MARKER (`nullptr`),
    //     which `lookupBareTypeName` returns as a null symbol — the walk
    //     below distinguishes that marker from "nothing is bound at all",
    //     because a marker is a scope's `names` entry whose value is null.
    //
    // It is deliberately NARROWER than `bindsTypeDeclaration` above: §8.1
    // names exactly these two shapes. A module-level user type of that name
    // is NOT one of them — §8.1 BANS it ("User code cannot redeclare or
    // replace `Object`"), and the ban is reported on the DECLARATION, so
    // claiming the root at the reference keeps that diagnostic standing.
    //
    // §2.2's arity rule governs the SHADOWING rule too ("For this collision
    // rule and the shadowing rule below, names are compared together with
    // their generic arity"): the root `Object` (arity 0) and a declaration
    // of arity 1 are TWO names, "neither colliding with nor shadowing the
    // other". So the shadowing declaration must carry the arity THIS
    // reference fixes — a nested `Object<T>` (arity 1) does not shadow the
    // root for a BARE reference, and a type parameter (arity 0) does not
    // shadow it for `Object<int>`.
    auto shadowsRootObject = [&](std::string_view name) -> bool {
        const std::size_t refArity = t.genericArgs.size();
        TypeSymbol* stoppedAt = nullptr;
        Symbol* cand = lookupBareTypeName(name, scope, &stoppedAt, &t);
        // §2.7's stop: the ordinary path reports that shape itself (a bare
        // name's search ends at the first enclosing type that has it), so
        // this is not a shadowing declaration here either.
        if (stoppedAt) return false;
        if (cand) {
            // A NESTED TYPE shadows the root — at its own arity.
            auto* nts = dynamic_cast<NestedTypeSymbol*>(cand);
            if (!nts || !nts->type) return false;
            return nts->type->genericParams.size() == refArity;
        }
        // A null candidate is the generic-parameter MARKER (a TYPE PARAMETER,
        // whose arity is 0) or nothing at all. The marker is the FIRST
        // scope's `names` entry for the name, with a null value — the very
        // binding `lookupBareTypeName` returned.
        for (Scope* s = scope; s; s = s->parent) {
            auto it = s->names.find(name);
            if (it == s->names.end()) continue;
            return it->second == nullptr && refArity == 0;
        }
        return false;
    };
    // Primitive check first.
    if (t.name->parts.size() == 1) {
        PrimitiveType prim = primitiveFromName(first);
        // fix #7992 (§8.1, §2.2, v0.350): the root `Object` (arity 0) and a
        // user's generic `Object<T>` (arity 1) are TWO names, not one — §8.1
        // "a generic `Object<T>` is a different name (§2.2)" — and §2.2's arity
        // rule selects between them by the arity the reference's type-argument
        // list fixes. So a reference that SUPPLIES type arguments does not
        // name the root at all: when the current module declares a type of
        // that name, the reference must resolve to THAT declaration, and the
        // ordinary name-resolution path below resolves it like any other user
        // type. The root keeps its own spelling (`Object`, and `System.Object`
        // — §2.7 rule 2), and a bare `Object` still names the root.
        //
        // The predicate is deliberately narrow: it is asked only of the
        // `Object` primitive, only of a reference that supplies type
        // arguments, and never of a name reached by its HOME module's
        // qualified name (`System.Object`, `import System as S; S.Object`) —
        // §2.3's row and §8.1's "and `System.Object` still reaches it" make
        // the qualified spelling name the ROOT by definition.
        const bool userDeclaredObject =
            prim == PrimitiveType::Object && !qualifiedBuiltin &&
            !t.genericArgs.empty() && bindsTypeDeclaration(first);
        // fix #8008 (§8.1, §2.7, §2.3, v0.350): §8.1's SHADOWING RULE — "a
        // nested type or a type parameter named `Object` shadows the root
        // under §2.7 as any declaration shadows an always-available name, and
        // `System.Object` still reaches it". A TYPE PARAMETER named `Object`
        // and a NESTED TYPE named `Object` each shadow the root, so a bare
        // `Object` in a type position must NOT be claimed as the root
        // primitive: the reference falls through to the ordinary
        // name-resolution path below, which binds the shadowing declaration
        // and applies the ordinary rules to it (a type parameter's §5.1
        // conversion rule, a nested type's §11.6/§22.12 member rules).
        //
        // The predicate is asked only of the `Object` primitive, and never of
        // a name reached by its HOME module's qualified name (`System.Object`,
        // `import System as S; S.Object`) — §2.3's row and §8.1's "and
        // `System.Object` still reaches it" make the qualified spelling name
        // the ROOT by definition.
        const bool shadowedObject =
            prim == PrimitiveType::Object && !qualifiedBuiltin &&
            shadowsRootObject(first);
        if (prim != PrimitiveType::None && !userDeclaredObject &&
            !shadowedObject) {
            ref.kind = TypeRef::Kind::Primitive;
            ref.primitive = prim;
            // Primitives shouldn't have generic args (sema enforces);
            // we still resolve them so the AST is fully visited.
            for (const auto& ga : t.genericArgs) {
                if (ga) resolveType(*ga, scope);
            }
            if (!t.genericArgs.empty()) {
                // fix #7992 (§8.1, §2.2, v0.350): the root `Object` gets its
                // OWN message — the root was named, and a generic `Object<T>`
                // is a DIFFERENT name the user may declare. The generic
                // primitive message stays for every other primitive, whose
                // name no user declaration can claim (§3.4).
                if (prim == PrimitiveType::Object) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        "`Object` is the root type and takes no generic "
                        "arguments (\xC2\xA7""8.1) \xE2\x80\x94 a generic "
                        "`Object<T>` is a different name (\xC2\xA7""2.2) and "
                        "must be declared by the user");
                } else {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        "primitive type cannot take generic arguments");
                }
            }
            return;
        }
    }
    // fix #5186 (§8.1 / §3.4, v0.311; stdlib §2.13): the qualified chain
    // head for the two §3.4-reserved primitive types whose module is
    // `System` (`System.Object`, `System.Type`). The bare-name primitive
    // check above only handles single-part spellings; the qualified form
    // is the §8.1 declaration that `Object`'s module is `System`, so a
    // `var o: System.Object := …` must type to the same Primitive as a
    // bare `var o: Object := …`. No `import System;` is needed (the
    // prefix is a §2.7 rule 1 pseudo-module for the two keyword names,
    // not a real user module). The lookup is gated on the EXACT
    // (prefix, member) pair — `System.<other>` would never reach this
    // block, and a user module named `System` would have shadowed the
    // prefix at the §2.7 rule 1 lookup site anyway.
    //
    // The full block is symmetric with the bare-name arm above: a single
    // primitive-kind TypeRef, the generic-args visit, the no-generic-
    // args guard. The qualified spelling participates in §3.4's
    // identical-type rule with the bare spelling: a `Shared<Object>` /
    // `Shared<System.Object>` parameter must accept both forms.
    if (t.name->parts.size() == 2 && first == "System" &&
        (t.name->parts[1] == "Object" || t.name->parts[1] == "Type")) {
        PrimitiveType prim = primitiveFromName(t.name->parts[1]);
        if (prim != PrimitiveType::None) {
            ref.kind = TypeRef::Kind::Primitive;
            ref.primitive = prim;
            for (const auto& ga : t.genericArgs) {
                if (ga) resolveType(*ga, scope);
            }
            if (!t.genericArgs.empty()) {
                // fix #7992 (§8.1, §2.2, v0.350): the qualified spelling
                // names the ROOT by definition (§2.3's row: the root is
                // reached by its module's qualified name; §8.1: "and
                // `System.Object` still reaches it"), so the message names
                // the root — a user's generic `Object<T>` is a different
                // name (§2.2) and is unaffected by this rejection.
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    "`Object` is the root type and takes no generic "
                    "arguments (\xC2\xA7""8.1) \xE2\x80\x94 a generic "
                    "`Object<T>` is a different name (\xC2\xA7""2.2) and "
                    "must be declared by the user");
            }
            return;
        }
    }
    // Look up the first part.
    Symbol* sym = nullptr;
    // fix #7085 (§2.7 chain-head row, v0.343): the ENCLOSING TYPE's member
    // of the chain head's name, DEFERRED — see the chain-head branch below
    // and the warning-row site after the `if (!sym)` block. Null unless the
    // chain head found one.
    Symbol* chainHeadEnclosingMember = nullptr;
    bool chainHeadHasEnclosingMember = false;
    // fix #7085: is `s` the scope of a TYPE BODY — §2.7's "Through nesting"
    // link? A type's body scope registers ONLY the type's generic parameters
    // and its NESTED TYPES (§11.3 / #482): never its fields, methods,
    // properties or events. So "the name is carried by a type-body scope" IS
    // "the enclosing type declares a member of that name", which is the
    // distinction §2.7's table turns on. The pairing is the one
    // `typeBodyScopes_` keeps (each body scope with the type that owns it).
    auto isTypeBodyScope = [this](const Scope* s) {
        for (const auto& entry : typeBodyScopes_)
            if (entry.first == s) return true;
        return false;
    };
    // fix #6383 follow-up (§2.7 "Through nesting", v0.338): §2.7's stop rule,
    // applied to the one shape it is stated for — a BARE name. A chain head
    // (`Box.Red`) is a different row of §2.7's normative table, where the
    // enclosing type's members rank "last, after aliases"; stopping the search
    // there would invert that row, so the stop is not applied to a multi-part
    // spelling.
    TypeSymbol* stoppedAt = nullptr;
    if (qualifiedBuiltin) {
        sym = nullptr;
    } else if (t.name->parts.size() == 1) {
        sym = lookupBareTypeName(first, scope, &stoppedAt, &t);
        if (stoppedAt) {
            // §2.7 "Through nesting": the search ended at an enclosing type
            // that HAS the name, and the member it has cannot be used in a
            // TYPE position — so no type is bound and the spelling is
            // unresolved, exactly as it is when the enclosing chain has no
            // such member at all (the control shape). Same rule, same
            // diagnostic text, one §2.7-naming hint added.
            std::string msg = std::string("unresolved type name `") +
                              std::string(first) + "`";
            const std::string hint = owningRenameHint(first);
            if (!hint.empty()) msg += "; " + hint;
            msg += std::string("; `") + std::string(first) + "` is a member of the enclosing type `" +
                   std::string(stoppedAt->name) +
                   "` — a bare name's search ends at the first enclosing type "
                   "that has it, whatever kind of member that is (§2.7 "
                   "Through nesting); qualify the type, or rename the member";
            ctx_.diagnostics().report(Severity::Error, t.span.begin, msg);
            ref.kind = TypeRef::Kind::Error;
            return;
        }
    } else {
        // fix #7085 (§2.7 chain-head row, v0.343): §2.7's NORMATIVE TABLE
        // ranks the enclosing type's accessible members LAST at a chain head
        // — "Chain head — name followed by `.`: Enclosing-type members rank:
        // last, after aliases" — and its prose says "Because the chain-head
        // member fallback ranks below imports, it is the one rule-1 source a
        // later-added import or type declaration can preempt — loudly in
        // practice, since the preempting type must itself host the accessed
        // member".
        //
        // The scope chain is walked innermost-first, and a type's OWN body
        // scope sits INSIDE the module scope: so the walk below DEFERS a hit
        // in a type-body scope (§2.7's "Through nesting" link — the
        // enclosing type's own scope) and keeps looking outward, through the
        // current module's declarations and the imported bare names. The
        // deferred member is used only when no earlier rule-1 position
        // answers the name (the site after the `if (!sym)` block below).
        //
        // A LOCAL scope (a block, a method's parameters) sits INSIDE the type
        // body scope and is NOT deferred: §2.7 rule 1 puts local scope
        // first, at every head shape.
        //
        // fix #7085 (round 2): a type body scope registers TWO kinds of name
        // — the type's NESTED TYPES and its GENERIC PARAMETERS (the
        // `typeScope.names[g.name] = nullptr` markers `resolveTypeDecl`
        // writes). Only the first kind is a MEMBER, and only a member is
        // ranked last by §2.7's chain-head row. A type parameter is not a
        // member, and §11.6 puts it out of scope in a nested type
        // ENTIRELY ("The enclosing type's type parameters are therefore not
        // in scope in a nested type's declaration … A reference to one is a
        // compile error naming this rule"), so it is not "ranked last" — it
        // must still be FOUND, so that §11.6's check fires and the
        // §11.6/§14.1 diagnostic is emitted. Deferring it would let the
        // name resolve outward to a module-level or imported type of the
        // same name, and DELETE that compile error.
        chainHeadEnclosingMember = nullptr;
        chainHeadHasEnclosingMember = false;
        for (Scope* s = scope; s; s = s->parent) {
            auto it = s->names.find(first);
            if (it == s->names.end()) continue;
            if (isTypeBodyScope(s)) {
                if (it->second == nullptr) {
                    // A TYPE-PARAMETER marker (§11.6) — not a member.
                    if (!chainHeadHasEnclosingMember) {
                        // Nothing else binds the name: the marker binds it
                        // (the name is unresolved as a type, and §11.6's
                        // check below diagnoses the reference).
                        break;
                    }
                    // An inner MEMBER already binds the name, and this
                    // (outer) parameter is out of scope in a nested type
                    // (§11.6) — so it is not a candidate at all; keep
                    // looking outward for the earlier rule-1 positions.
                    continue;
                }
                if (!chainHeadHasEnclosingMember) {
                    chainHeadEnclosingMember = it->second;
                    chainHeadHasEnclosingMember = true;
                }
                continue;  // §2.7 chain-head row: ranks LAST
            }
            sym = it->second;
            break;
        }
        // fix #7013 (§2.2, §11.6, v0.340): the CHAIN HEAD is a bare
        // enclosing segment, and §11.6 says "A bare enclosing segment fixes
        // arity 0" — A.5 admits a type-argument list after the LAST segment
        // only, so the head of a dotted type name is always arity 0. §2.2's
        // arity rule then selects among rule 1's candidates: "a reference
        // resolves to the first, in that rule's order, whose arity its
        // type-argument list fixes". A generic head is therefore NOT a
        // candidate for a chain head — and §11.6 agrees ("In a type position,
        // therefore, no name passes through a generic enclosing type").
        //
        // So when the scope lookup found a GENERIC type for the head, the
        // arity-0 candidate is the imported non-generic type of the same
        // name, and §2.2's shadowing rule (which compares names "together
        // with their generic arity") says the current module's `C<T>` does
        // not shadow it. Select it here so `C.N` reaches the imported `C`'s
        // nested type instead of the §11.6 arity error.
        //
        // When there is no such candidate, `sym` stays the generic head and
        // the existing §11.6 arity error stands (nothing else changes).
        if (TypeSymbol* head = dynamic_cast<TypeSymbol*>(sym)) {
            if (!head->genericParams.empty()) {
                // Rule 1's SCOPE positions, in order: local scope, then the
                // current module's declarations (the enclosing type's
                // accessible members rank LAST at a chain head — see the
                // walk above). A candidate whose arity does not match is
                // SKIPPED, not fatal (§2.2's rule is "the first, in that
                // rule's order, whose arity its type-argument list
                // fixes"). A scope entry that is not a TYPE is not an arity
                // candidate at all — §2.2's rule selects among "the types
                // rule 1 of §2.7 finds" — so the walk stops there and the
                // name stays bound to that non-type, as before.
                TypeSymbol* selected = nullptr;
                for (Scope* s = scope; s; s = s->parent) {
                    auto it = s->names.find(first);
                    if (it == s->names.end()) continue;
                    // fix #7085: the enclosing type's members rank LAST at a
                    // chain head, so they are not consulted here — the
                    // IMPORTED position comes first, and the deferred member
                    // is the last candidate (below).
                    if (isTypeBodyScope(s)) continue;
                    auto* ts = dynamic_cast<TypeSymbol*>(it->second);
                    if (!ts) break;  // a non-type binds the name here
                    if (ts->genericParams.empty()) {
                        selected = ts;
                        break;
                    }
                    // Arity mismatch — skip this candidate, keep looking.
                }
                std::vector<std::string> ambiguousModules;
                if (!selected) {
                    // Rule 1's IMPORTED positions.
                    selected = selectImportedTypeByArity(
                        ctx_, sourceImports_, first, 0, &ambiguousModules);
                }
                if (!selected && chainHeadHasEnclosingMember) {
                    // fix #7085: the enclosing type's member is the LAST
                    // rule-1 candidate at a chain head, so it is consulted
                    // only when neither the scope positions nor the imports
                    // hold an arity-0 type of the name. A nested type of the
                    // enclosing type is carried as a `NestedTypeSymbol`
                    // (§11.3 / #482), whose TYPE is the candidate.
                    if (auto* nts = dynamic_cast<NestedTypeSymbol*>(
                            chainHeadEnclosingMember)) {
                        if (nts->type && nts->type->genericParams.empty())
                            selected = nts->type;
                    } else if (auto* ts = dynamic_cast<TypeSymbol*>(
                                   chainHeadEnclosingMember)) {
                        if (ts->genericParams.empty()) selected = ts;
                    }
                }
                if (selected) {
                    sym = selected;
                } else if (!ambiguousModules.empty()) {
                    // fix #7083 (§2.2, v0.343): §2.2 requires the collision
                    // diagnostic to cite BOTH ORIGINS — "When two imported
                    // modules export the same public name, the bare name is
                    // ambiguous: using it unqualified is a compile error citing
                    // both origins; the fix is qualification (full module name
                    // or an alias)". The origin modules are named here, in a
                    // deterministic (sorted) order.
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("bare name `") + std::string(first) +
                        "` is ambiguous: imported modules " +
                        citeOriginModules(ambiguousModules) +
                        " export a type with this name and arity; qualify it "
                        "via a module-qualified name or an import alias "
                        "(\xC2\xA7""2.2)");
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
            }
        }
    }
    // fix #7578 (§2.2 / §2.8.3 rule 3, v0.361): §2.2's arity selection over
    // the MODULE'S OWN declarations — the local candidates of §2.7 rule 1.
    // The scope table holds ONE symbol per name (`Scope::names`), so with two
    // same-named module types of DIFFERENT arities — the prelude's `enum
    // DayOfWeek` (arity 0) beside a user's `class DayOfWeek<T>` (arity 1),
    // which #7578's injection fix makes possible — the table cannot say which
    // of them a reference means, and the table's answer (the LAST declaration
    // inserted) is the wrong one for a bare name. §2.2's rule says which: "a
    // reference resolves to the first, in that rule's order, whose arity its
    // type-argument list fixes" — a bare name fixes arity 0. §2.8.3 rule 3
    // makes the arity part of a type's identity ("its declaring module name,
    // its qualified type name ..., and its generic arity"), so the two are two
    // types and each reference reaches its own.
    //
    // Only an EXACT arity match overrides the scope table's symbol: the
    // imported-types table below (#5172) owns the case where a LOCAL
    // declaration's arity does not match and an IMPORTED type's does, and a
    // local type (§21.10) is left to the module-children fallback below,
    // which owns its scope extent.
    {
        std::size_t refArity7578 = t.genericArgs.size();
        auto* tsym7578 = dynamic_cast<TypeSymbol*>(sym);
        if (tsym7578 && !tsym7578->isLocalType &&
            tsym7578->genericArity != refArity7578 && ctx_.module()) {
            if (TypeSymbol* sel = selectModuleTypeByArity(
                    ctx_.module()->children, first, refArity7578)) {
                if (sel != tsym7578 && sel->genericArity == refArity7578)
                    sym = sel;
            }
        }
    }
    if (!sym) {
        // Unknown — but a null lookup may also mean "name is in scope as
        // a generic-param marker" (we used nullptr to indicate that).
        // Distinguish by checking if the value is nullptr — not just key
        // presence, which would also match any real symbol (type name, etc.)
        // stored in the scope.
        bool isGeneric = false;
        if (!qualifiedBuiltin) {
            // fix #7085 (round 2): when the chain head bound the name to the
            // enclosing type's MEMBER (the deferred one — §2.7's chain-head
            // row ranks it last), a type-parameter marker further out is NOT
            // a candidate for the name: §11.6 puts the enclosing type's type
            // parameters out of scope in a nested type, so the name is the
            // member's — and the member's own type wins the chain.
            if (!chainHeadHasEnclosingMember) {
                for (Scope* s = scope; s; s = s->parent) {
                    auto it = s->names.find(first);
                    if (it != s->names.end() && it->second == nullptr) {
                        isGeneric = true;
                        break;
                    }
                }
            }
        }
        if (isGeneric) {
            // Generic parameter — record as a Named with no declaration.
            // Sema slice 3+ will treat generic-param TypeRefs specially.
            ref.kind = TypeRef::Kind::Named;
            ref.declaration = nullptr;
            // §21.10 "Restrictions (v1)" (v0.334): "A local type may not
            // reference an enclosing generic parameter (an enclosing method's
            // or class's `T`) — a compile error naming the rule." A local type
            // declares no type parameters of its own (the parser rejects the
            // GenericParams? slot), so a generic-param marker reached from
            // inside one belongs to an ENCLOSING declaration by construction —
            // there is no own-param carve-out to admit, which is what
            // separates this from §11.6's nested-type rule below.
            //
            // Left undiagnosed this is the same silent-corruption class #3584
            // fixed for nested types: the TypeRef above records
            // `declaration = nullptr` and an unspecialized layout, so every
            // instantiation shares one struct and the first one's field layout
            // is what later stores corrupt.
            // fix #6911: a generic METHOD declared on the local type binds its
            // OWN type parameters, which are not "enclosing" ones. The local
            // walk below nulls `currentMethodGenericParams_` for everything but
            // a member method (whose `resolveMember` sets it to that method's
            // parameters), so a hit here is the local type's own method `<T>`.
            bool ownLocalMethodParam = false;
            if (inLocalTypeMembers_ && currentMethodGenericParams_) {
                for (const auto& gp : *currentMethodGenericParams_)
                    if (gp.name == first) {
                        ownLocalMethodParam = true;
                        break;
                    }
            }
            // fix #6968 (§21.10, §11.6, v0.340): a generic type NESTED in a
            // local type "follows its own rules" (§11.6), so its own `<T>` is
            // not an enclosing parameter. resolveTypeDecl records the
            // declaration being walked; the local-type walk clears it.
            if (inLocalTypeMembers_ && !ownLocalMethodParam &&
                currentTypeDeclGenericParams_) {
                for (const auto& gp : *currentTypeDeclGenericParams_)
                    if (gp.name == first) {
                        ownLocalMethodParam = true;
                        break;
                    }
            }
            if (inLocalTypeMembers_ && !ownLocalMethodParam) {
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    std::string("local type references the enclosing "
                                "generic parameter `") +
                        std::string(first) +
                        "` — a local type may not reference an enclosing "
                        "generic parameter (§21.10); the type would be "
                        "implicitly generic, making its identity, equality "
                        "synthesis and boxed conformances per-instantiation");
                ref.kind = TypeRef::Kind::Error;
                return;
            }
            // fix #3584 (§11.6 / §14.1, v0.286): a nested type declared
            // inside a generic enclosing class (`class Outer<T> { class Tag {
            // _v: T } }`) silently uses the enclosing class's type parameter
            // T. The compiler previously accepted it, but `classStruct`
            // produced an UNSPECIALIZED layout with `_v` lowered to the i32
            // placeholder — every instantiation of `Outer.Tag` (Outer<int>.Tag,
            // Outer<string>.Tag, …) shared the same struct, so the first
            // instantiation's layout was the one every subsequent store
            // corrupted. A `string` payload read back as a ptr-shaped `int`
            // (4423056 in the issue's repro); an `owned` payload would be a
            // use-after-free-class defect rather than a wrong-value bug.
            //
            // Detect the violation here: if the current type is a nested
            // type (its `enclosingTypePath` is non-empty) and the referenced
            // name is NOT one of its OWN generic-parameter names, the name
            // resolves through a parent scope to the enclosing class's
            // parameter — the bug. A method's own generic-parameter names
            // (currentMethodGenericParams_) are allowed so a generic method
            // inside a nested type can still name its own type parameters;
            // naming the enclosing class's `T` from such a method is the
            // same violation and is caught by the same test.
            //
            // The spec is silent on the spelling (§11.6 / §14.1 / §2.8.3
            // rule 3 — A.5 admits no argument list on an enclosing
            // segment), and the only spec-adjacent precedent is the local
            // type's "may not reference an enclosing generic parameter"
            // restriction. Until a per-instantiation spelling lands, a
            // clear diagnostic at the DECLARATION site is the sound fix —
            // the alternative is silent corruption at runtime.
            if (currentOuterType_ &&
                !currentOuterType_->enclosingTypePath.empty()) {
                bool isOwnParam = false;
                for (const sema::Symbol* gp :
                     currentOuterType_->genericParams) {
                    if (gp && gp->name == first) {
                        isOwnParam = true;
                        break;
                    }
                }
                if (!isOwnParam && currentMethodGenericParams_) {
                    for (const auto& gp : *currentMethodGenericParams_) {
                        if (gp.name == first) {
                            isOwnParam = true;
                            break;
                        }
                    }
                }
                if (!isOwnParam) {
                    // The scope chain carries the generic-param markers as
                    // nullptr, but there is no scope→type mapping — so the
                    // OWNING type is found by walking the §2.7 *Through
                    // nesting* chain of §11.6's rule, the same walk the
                    // `where` clause site of that rule walks
                    // (src/sema/NestedTypeScope.hpp).
                    //
                    // fix #10702 (§11.6 / §14.1, v0.376): the §11.6
                    // diagnostic is ONE sentence, shared with the `where`
                    // clause site (src/sema/NestedTypeScope.hpp) — the same
                    // rule, refused the same way, says the same thing. The
                    // remedy names the ACTUAL nested type and the ACTUAL
                    // parameter (it used to name `Tag` and `T` whatever the
                    // declaration was, so the advice did not fit the code it
                    // was attached to).
                    //
                    // The enclosing type named is the one that DECLARES the
                    // parameter — not always the IMMEDIATE enclosing type:
                    // §11.6 finds the parameter "at its type's link of
                    // §2.7's *Through nesting* chain (rule 1)", and in
                    // `class Outer<T> { class Inner<U> { class Deep { _x:
                    // T } } }` the link that holds `T` is `Outer`'s, not
                    // `Inner`'s. The chain and the lookup of the declaring
                    // link are the tree's shared ones (the same ones the
                    // `where` clause site of this rule walks), so the two
                    // sites cannot disagree about whose parameter it is.
                    const TypeSymbol* owner = enclosingTypeDeclaringParam(
                        enclosingTypeChain(typePathMap(ctx_.module()),
                                           currentOuterType_),
                        first);
                    const std::string ownerPath =
                        owner ? owner->arityEnclosingPath()
                              : currentOuterType_->enclosingTypePath;
                    const std::string nestedName(currentOuterType_->name);
                    const std::string paramName(first);
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        nestedTypeEnclosingParamMessage(
                            nestedName, paramName,
                            ownerPath,
                            std::string("Declare `") + nestedName +
                                "` as its own generic (`class " + nestedName +
                                "<U>` and use `U` instead of `" + paramName +
                                "`), move `" + nestedName +
                                "` to module scope, or make the enclosing "
                                "class carry the field instead of the nested "
                                "type"));
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
            }
            // fix #6530 (§14.1, v0.355): record ON THIS TypeRef that the
            // spelling bound to a type parameter of the scope it was resolved
            // in, so a later reader can tell it from a built-in of the same
            // name that reached the same body from another declaration. The
            // record is per-resolution (per TypeRef), not on `t`: the same
            // AST node can be resolved again in another scope (an alias body
            // at each of its use sites), where the answer may differ.
            //
            // fix #8213 (§27.8, v0.355): the record is TRI-STATE — this arm
            // writes `Param`, the resolver's default (set at the top of
            // resolveNamed) writes `NotParam`, and a spelling the resolver
            // never resolved keeps `Unknown`.
            ref.typeParam = TypeRef::TypeParamBinding::Param;
            return;
        }
        // fix #5172 (§2.2, v0.310): arity selects among rule 1's types.
        // `lookupName` returned the FIRST scope entry for `first`, which
        // honors the §2.2 current-module-shadowing rule for bare (arity=0)
        // references; but for a reference that supplies generic arguments
        // (`t.genericArgs.size() > 0`) the spec requires arity to select
        // among rule 1's types — a local non-generic `Counter` (arity 0)
        // must NOT block a `Counter<int>` from finding an arity-matching
        // `Counter<K>` (arity 1) somewhere in rule 1's candidate set. Walk
        // the imported-types side table (`importedByArity_`, populated in
        // TypeResolution.cpp's collision-tracking loop) for a (name, refArity)
        // match and, if found, override `sym` with it. The bare-name
        // current-module-shadowing behaviour for arity=0 is unchanged
        // (refArity=0 → no lookup, scope stays wins).
        //
        // When the looked-up sym is itself a TypeSymbol whose arity matches,
        // we keep it — the local declaration WINS over the imported one for
        // the same (name, arity) per §2.2's collision rule's mirror. When
        // the looked-up sym is NOT a TypeSymbol (e.g. a LocalSymbol,
        // ParameterSymbol, TypeAliasSymbol), the arity check below would
        // yield a misleading diagnostic; skip the override in that case.
        //
        // The builtin arity table (Slice S24 below) is ALSO a §2.7 rule 1
        // candidate set: a local non-generic `Set` shadows the bare-name
        // scope entry for `Set`, but for `Set<int>` the §2.3 always-
        // available builtin `Set<K>` (arity 1, in `builtinTypeArity` below)
        // matches the reference's arity. The lookup in `importedByArity_`
        // is empty here (the builtin is not in the import-tracked side
        // table), so we additionally fall through to Slice S24 by clearing
        // `sym` — the next block's `if (t.name->parts.size() == 1)` check
        // re-derives the builtin arity and emits the matching `Named` ref.
        {
            std::size_t refArity = t.genericArgs.size();
            if (refArity > 0 && !qualifiedBuiltin) {
                auto* tsymSym = dynamic_cast<TypeSymbol*>(sym);
                bool symArityMatches = tsymSym &&
                                       tsymSym->genericParams.size() == refArity;
                if (!symArityMatches) {
                    auto it = importedByArity_.find(
                        std::make_pair(std::string(first), refArity));
                    if (it != importedByArity_.end() && it->second) {
                        sym = it->second;
                    } else if (t.name->parts.size() == 1) {
                        // Builtin arity table fallback: when no imported
                        // type matches (e.g. local non-generic `Set`
                        // shadowed the auto-imported `Set<K>` in the
                        // bare-name scope), check the §2.3 always-available
                        // builtin list. If the reference's arity matches
                        // the builtin's, the local declaration does NOT
                        // block it — clear `sym` so Slice S24 below
                        // records the builtin Named ref instead of the
                        // arity check (line 4000+ in this file) emitting
                        // "generic-argument count does not match type's
                        // generic-parameter count" against the local
                        // declaration.
                        int builtinAr = builtinTypeArity(first);
                        // fix #7084 (§2.2, §2.3, v0.343): the SENTINEL
                        // `kBuiltinTaskLike` means the `Task` family is
                        // available at arity 0 AND 1 (§2.3 Row 5), so the
                        // comparison is the one Slice S24 makes below, not a
                        // plain equality against the table's (negative) value
                        // — with the plain equality the two sentinel names can
                        // never match a reference's arity here. NOTE (MEASURED
                        // by reading this block): at its present site the
                        // branch assigns `sym = nullptr` INSIDE `if (!sym)`,
                        // so it is a no-op today — the always-available names
                        // are resolved by Slice S24, which is where the
                        // sentinel decides. The comparison is made
                        // consistent with Slice S24 so the two sites cannot
                        // disagree.
                        bool builtinArityMatches = false;
                        if (builtinAr != kNotBuiltin) {
                            builtinArityMatches =
                                (builtinAr == kBuiltinTaskLike)
                                    ? (refArity == 0 || refArity == 1)
                                    : (refArity ==
                                       static_cast<std::size_t>(builtinAr));
                        }
                        if (builtinArityMatches) {
                            sym = nullptr;
                        }
                    }
                }
            }
        }
        // Slice S24 (§2.3): always-available built-in type names
        // resolve without import. They have no user TypeSymbol, so
        // we record a Named ref with a null declaration and verify
        // generic arity against the spec's declared form.
        if (t.name->parts.size() == 1) {
            // fix #5140 (§2.3, v0.309): the bare always-available name
            // collides with an imported public of the same identifier —
            // emit the §2.3 diagnostic and turn the TypeRef into an
            // Error so downstream passes do not paper over the error
            // with a degraded zero/null value. Each side is reachable
            // by qualification (the always-available one through its
            // §2.7-rule-2 module-qualified form, the imported one
            // through its source module's dotted name or an alias).
            // The check runs BEFORE the `builtinTypeArity` arm because
            // the always-available set is broader than the builtin-type
            // table (e.g. `BitReader` is in `isAlwaysAvailableBareName`
            // but not in `builtinTypeArity` — the spec's §2.3 Row 10
            // whole-stdlib§4 promise).
            // `Counter` (§2.3 Row 10 / stdlib §4.20) is held pending
            // the (identifier, generic arity) keying spec question, so
            // `isAlwaysAvailableBareName` is paired with the TypeRes-
            // olution.cpp gate that excluded `Counter` at population —
            // here we mirror it so the diagnostic never fires for the
            // held rows even if some other path set the flag.
            if (!qualifiedBuiltin &&
                !ambiguousAlwaysAvailableNames_.empty() &&
                ambiguousAlwaysAvailableNames_.count(std::string(first)) &&
                first != "Counter") {
                auto impIt = ambiguousAlwaysAvailableNameImportingModule_
                    .find(std::string(first));
                std::string importingModule =
                    (impIt !=
                     ambiguousAlwaysAvailableNameImportingModule_.end())
                        ? impIt->second : std::string("(unknown module)");
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    std::string("bare name `") + std::string(first) +
                    "` is ambiguous: an imported public from `" +
                    importingModule +
                    "` shadows the always-available type; qualify it "
                    "via a module-qualified name (e.g. `" + importingModule +
                    "." + std::string(first) +
                    "`) or an import alias (\xC2\xA7""2.3 / \xC2\xA7""2.2, "
                    "v0.309; fix #5140)");
                ref.kind = TypeRef::Kind::Error;
                return;
            }
            int arity = builtinTypeArity(first);
            if (arity != kNotBuiltin) {
                // §2.15 / issue #631: BinarySerializer / BinaryDeserializer
                // live in System.Serialization and require an explicit
                // `import System.Serialization;` (stdlib §2.15). The
                // compiler previously resolved them unconditionally (like the
                // always-available builtins), which caused silent codegen on
                // no-import code and a segfault at runtime. Emit a compile
                // error when the required import is absent. The TypeRef is
                // still populated so the pass does not cascade further errors.
                if ((first == "BinarySerializer" ||
                     first == "BinaryDeserializer" ||
                     first == "JsonSerializer" ||
                     first == "JsonDeserializer" ||
                     first == "JsonOptions") &&
                    !sourceImports_.count("System.Serialization")) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("`") + std::string(first) +
                        "` is declared in `System.Serialization` and "
                        "requires `import System.Serialization;` "
                        "(\xC2\xA7""2.15, #631)");
                }
                // §8 / issue #5034: Stopwatch (§8.1) and Debug (§8.2) live in
                // System.Diagnostics (stdlib §8) and require an explicit
                // `import System.Diagnostics;` (spec §2.3, v0.307: "All other
                // library modules require explicit `import`"). Before this
                // gate the admission table above let both resolve without
                // import, which contradicted §2.3 and silently codegen'd
                // programs with a hidden module dependency. Mirrors the
                // System.Serialization pattern above (issue #631); sibling
                // of #3807 (System.IO / System.Threading, not yet enforced).
                if ((first == "Stopwatch" || first == "Debug") &&
                    !sourceImports_.count("System.Diagnostics")) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("`") + std::string(first) +
                        "` is declared in `System.Diagnostics` and "
                        "requires `import System.Diagnostics;` "
                        "(\xC2\xA7""2.3, #5034)");
                }
                ref.kind = TypeRef::Kind::Named;
                ref.declaration = nullptr;
                int n = static_cast<int>(t.genericArgs.size());
                bool ok = (arity == kBuiltinTaskLike) ? (n == 0 || n == 1)
                                                      : (n == arity);
                if (!ok) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("generic-argument count does not "
                                    "match built-in type `") +
                        std::string(first) + "`");
                }
                for (const auto& ga : t.genericArgs) {
                    if (!ga) continue;
                    ref.genericArgs.push_back(resolveType(*ga, scope));
                }
                // stdlib §4.20 (#8472): `Counter<K>` is resolved as the
                // `Dictionary<K, int>` it is lowered onto — the counts are
                // `int` and "the key regime is `Dictionary`'s" — with the
                // `counterView` bit keeping the TYPE distinct (TypeRef.hpp).
                if (first == "Counter" && ok) {
                    ref.genericArgs.push_back(
                        ctx_.primitiveTypeRef(PrimitiveType::Int, false));
                    ref.aliasResolvedHead = "Dictionary";
                    ref.counterView = true;
                }
                // stdlib §4.2 / §14.4 (#1327, v0.165): owning collection types
                // require a class or interface element type; value types (all
                // primitives, records, enums, value builtins, inline arrays,
                // function values, the unit type) have no disposal obligation
                // and cannot be owned.  Per §3.6 this is a per-instantiation
                // check at every typing site — typed local, field, parameter,
                // return type, and `new` — not only `new`.  Nullable class /
                // interface wrappers are admitted (the `?` does not change the
                // underlying type's class-ness).  The owned slot is `T` (slot 0)
                // for the list/set/stack/queue families and `V` (slot 1, the
                // value) for `OwningDictionary<K, V>` (the key K is value-like
                // by design, §28.11).
                // fix #2735: the slot table lives in ONE place
                // (owningCollectionOwnedSlot above), shared with the
                // cross-module instantiation-site walk.
                std::size_t ownedSlot = owningCollectionOwnedSlot(first);
                if (ownedSlot != static_cast<std::size_t>(-1) &&
                    ownedSlot < ref.genericArgs.size()) {
                    const TypeRef* el = ref.genericArgs[ownedSlot];
                    // #2713: the decision itself lives in ONE place, shared with
                    // the per-instantiation Pass 2 below, so the two sites cannot
                    // give different answers for the same element type.
                    std::string badDesc = owningElementBadDesc(el);
                    // #2713 / §3.6 rule 2: an unresolved generic parameter is
                    // admitted here (owningElementBadDesc returns "") because no
                    // concrete type is known at a declaration site.  Record the
                    // site so checkOwningElementInstantiations() can re-run the
                    // same predicate against the binding each instantiation of
                    // the enclosing generic type supplies.  Only a BARE
                    // single-part parameter name is recordable: a composite or
                    // concrete element (`OwningArray<Foo>`,
                    // `OwningLinkedList<OwningArray<C>>`) was already decided
                    // above and carries no deferred obligation.
                    if (badDesc.empty() && el &&
                        el->kind == TypeRef::Kind::Named && !el->declaration &&
                        el->astNode && el->astNode->name &&
                        el->astNode->name->parts.size() == 1 &&
                        el->genericArgs.empty() && currentOuterType_) {
                        // #2713: the name must be one the ENCLOSING TYPE binds.
                        // A generic method may declare a parameter of the same
                        // name, SHADOWING the type's — `class Box<T>` with
                        // `method M<T>()` — and nothing forbids it (Appendix
                        // A.3's `GenericParam ::= Variance? Identifier` imposes
                        // no uniqueness; there is no shadowing diagnostic in
                        // sema or the parser). Inside such a method the name
                        // denotes the METHOD's parameter, whose binding the
                        // enclosing type's instantiations know nothing about,
                        // so recording it would validate the method's `T`
                        // against `Box`'s and FALSELY REJECT a legal program.
                        // A method parameter that does not shadow is skipped by
                        // the same test, which is correct for the same reason:
                        // generic-method bindings are not in instantiations_ at
                        // all. That residual is filed as #2736(a); a false
                        // reject would be strictly worse than carrying it.
                        //
                        // fix #2742: the test itself now lives in ONE place
                        // (Resolver::nameBoundByCurrentMethod) — it had been
                        // hand-inlined here and at two more recorders while two
                        // OTHER recorders lacked it entirely.
                        if (!nameBoundByCurrentMethod(el->headName()))
                            owningElementSites_.push_back(
                                {first, el->headName(), &t, currentOuterType_});
                    }
                    if (!badDesc.empty()) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("`") + std::string(first) +
                            "` requires a class or interface element type "
                            "(stdlib \xC2\xA7""4.2 / \xC2\xA7""14.4, #1327) "
                            "\xE2\x80\x94 " + badDesc + " has no disposal "
                            "obligation and cannot be owned in an owning "
                            "collection. Use `" +
                            // v0.168 (#1372): strip the 6-char `Owning` prefix
                            // (was 5-char `Owned`) to name the borrowing
                            // counterpart (e.g. OwningArray → Array).
                            std::string(first.substr(6)) +
                            "<\xE2\x80\xA6>` for value elements.");
                    }
                }
                // stdlib §4.19 / spec §3.6 rule 2 (issue #9238):
                // `FrozenArray<T>`'s element-type restriction. §4.19 (v0.361)
                // restricts T "to sendable value types and `string`", "a
                // compiler-intrinsic restriction in the `Atomic<T>` style,
                // checked at instantiation per language spec §3.6", with the
                // diagnostic §4.19 quotes: "FrozenArray<T> requires a sendable
                // value type or string; T is not eligible. For class elements,
                // frozen ownership trees are a designed future extension."
                //
                // This is the TYPE position: the annotation, the alias body,
                // the field and parameter types, the return type, a type
                // argument (`Shared<FrozenArray<T>>`) and `new FrozenArray<T>`
                // all spell the type as an `ast::Type` and are resolved HERE.
                // §3.6 rule 2 makes the check a per-instantiation one, so it
                // runs at every such site — not only at the construction.
                //
                // A USER-declared `class FrozenArray<T>` never reaches this
                // arm: it resolves to a TypeSymbol in scope, so the builtin
                // branch is not taken (§2.2 — a user declaration wins the
                // bare name).
                if (first == "FrozenArray" && ok &&
                    !ref.genericArgs.empty() && ref.genericArgs[0]) {
                    const TypeRef* el = ref.genericArgs[0];
                    switch (frozenArrayElementVerdict(el, ctx_)) {
                    case FrozenArrayElement::Ineligible:
                        reportFrozenArrayElementRejected(ctx_, t.span.begin, el);
                        break;
                    case FrozenArrayElement::Undecided:
                        // A bare generic parameter: no concrete element type
                        // is known here, so the verdict belongs to the
                        // instantiation that binds it (§3.6 rule 2). The
                        // per-instantiation sweep
                        // (the ExprTC pass's
                        // checkDeferredFrozenArrayElementInstantiations) reads
                        // it.
                        recordFrozenArrayElementSite(el);
                        break;
                    case FrozenArrayElement::Eligible:
                        break;
                    }
                }
                // §14.2/§14.4 (fix #4305, SHARPENED by send-back review): a
                // null-declaration builtin generic (this whole
                // `if (arity != kNotBuiltin)` branch — no synthesized
                // TypeSymbol) has no `tsym` for `checkGenericConstraints`
                // below (its `if (tsym && ...)` gate) to run against, so a
                // `where <slot>: class` constraint declared on the type's OWN
                // stdlib signature was never verified for any of them.
                // Measured (issue #4305): `default(DrainedEntry<int,
                // SomeRecord>)` compiled and ran clean despite `DrainedEntry
                // <K, V>: IDisposable where V: class` (stdlib §4.9).
                //
                // Spec §14.4's "Class-only restriction on owning generics"
                // paragraph (v0.298; heading "`owned` and generic type
                // arguments" > "Generic constraints and class types" — NOT
                // §14.2, which only defines the general `where T: class`
                // meaning) names THIRTEEN types under one sentence: "Most
                // standard-library owning types (`OwningArray<T>`,
                // `OwningLinkedList<T>`, `OwningSet<T>`, `OwningStack<T>`,
                // `OwningQueue<T>`, `OwningDictionary<K, V>`, `OwningTask<T>`,
                // `IOwningEnumerable<T>`, `IOwningEnumerator<T>`,
                // `IOwningAsyncEnumerable<T>`, `IOwningAsyncEnumerator<T>`,
                // `IOwningCollection<T>`, `IOwningList<T>`) restrict their
                // element type T to class and interface types. ... the
                // standard-library owning types are compiler-enforced to
                // reject the runtime-managed reference types (`string`,
                // function values)." That is STRICTER than the general
                // `where T: class` (§14.2: "Non-nullable reference types
                // only — classes ..., interfaces, `string`, function
                // types" — string/function ARE admitted generically) and
                // the very next spec sentence adds a second divergence:
                // "Nullable class types and interfaces are admitted. The
                // owning-type instantiation rule checks the *underlying*
                // type, not the nullable-wrapper" — the opposite of the
                // general `where T: class`, which requires non-null T.
                //
                // This table covers every null-declaration builtin generic
                // whose stdlib declaration carries a plain `where <slot>:
                // class` constraint AND is not already enforced by a
                // different, purpose-built check. The candidate set was
                // derived MECHANICALLY (send-back review of the original
                // fix, which re-read the doc by eye and missed two): every
                // arity>=1 name in `builtinTypeArity` above was
                // cross-referenced against every TYPE-LEVEL (not
                // method-level) `where <slot>: ...` declaration clause in
                // docs/Bezel_Standard_Library.md. That sweep added exactly
                // two names beyond the eight below: `IOwningCollection<T>`
                // and `IOwningList<T>` (stdlib §4.2, arity 1, slot 0) — both
                // named in the identical §14.4 sentence quoted above as
                // their four already-covered `IOwning*Enumerable/Enumerator`
                // siblings, in neither this table nor the `ownedSlot`
                // exclusion below. No other name fell out of the sweep:
                //   - OwningArray/OwningSet/OwningStack/OwningQueue/
                //     OwningLinkedList (slot 0) and OwningDictionary (slot 1)
                //     are DELIBERATELY EXCLUDED: the `ownedSlot` /
                //     `owningElementBadDesc` check immediately above (stdlib
                //     §4.2/§14.4, #1327) already enforces their identical
                //     requirement.
                //   - `OwningTask<T>` is in `builtinTypeArity` but has no
                //     standalone type-level `where` clause anywhere in the
                //     stdlib doc to register — every `where T: class` hit
                //     naming it (`Task.FromOwnedResult<T>`, `Task.WhenAll<T>`)
                //     is a constraint on that STATIC METHOD's own T, checked
                //     via the method's real TypeSymbol/genericParams, not
                //     this null-declaration-TYPE gap.
                //   - IComparable/IEquatable/IEqualityComparer/IReadOnlySpan/
                //     INumber/ISteppable/IParsable (the latter three declare
                //     a self-referential `where T: <IName><T>` type-bound,
                //     not a `class`-kind constraint, on their OWN type
                //     parameter) get a REAL synthesized TypeSymbol
                //     (`SemaContext::isSynthesizedBuiltinInterfaceName`,
                //     `ctx_.builtinInterfaceSym` a few lines below) — `tsym`
                //     is non-null for them, so `checkGenericConstraints`'s
                //     `if (tsym && ...)` gate below already runs for them;
                //     they were never part of the null-declaration
                //     population this fix patches.
                //   - Atomic/AtomicInteger (`where T: value`), Channel/
                //     ChannelSender (`where T: sendable`), and
                //     SortedDictionary/SortedSet (`where K/T:
                //     IComparable<K/T>`, a self-referential type bound) are a
                //     DIFFERENT constraint kind each — not `class` — and are
                //     out of scope for this table; measured still-open and
                //     filed separately (issue #4318).
                //
                // Reuses `owningElementBadDesc` (TypeResolution_Checks.cpp,
                // NOT modified by this fix — held this cycle) directly,
                // rather than `checkOneConstraint`'s `kind="class"` arm the
                // original fix used: `owningElementBadDesc` is the SAME
                // authority the `ownedSlot` check immediately above calls,
                // and §14.4 enumerates this table's names in the identical
                // sentence as the six `ownedSlot` covers — provably the same
                // question (§6/§25), not a predicate reused on a hunch.
                // `checkOneConstraint`'s generic `"class"` arm was measured
                // to answer that question WRONG on both divergences quoted
                // above: (a) it calls `categorize()`, whose Primitive/
                // Function arms classify `string`/`Function` as `Reference`
                // — not `Value` — so it never rejects them (measured:
                // `IOwningEnumerable<string>` compiled clean on the
                // original fix's binary); (b) it unconditionally rejects
                // `arg->nullable`, the OPPOSITE of §14.4's nullable-class-
                // admitted carve-out. `owningElementBadDesc` gets both
                // right already: it never inspects `->nullable` (a value
                // kind is bad whether or not it is nullable; a class/
                // interface kind is fine either way), and its Primitive/
                // Function arms reject `string`/function outright. The
                // deferred-generic-parameter behaviour is unchanged: an
                // unresolved type parameter reaches `owningElementBadDesc`'s
                // same "no declaration, not a value builtin" fallthrough
                // that returns "" (admitted/deferred), matching
                // `checkOneConstraint`'s `categorize() == Unknown` defer.
                {
                    struct NullDeclClassConstraint {
                        std::string_view name;
                        std::size_t slot;
                        std::string_view paramName;
                    };
                    static constexpr NullDeclClassConstraint
                        kNullDeclClassConstraints[] = {
                            {"DrainedEntry", 1, "V"},               // §4.9
                            {"Shared", 0, "T"},                     // §2.16
                            {"Weak", 0, "T"},                       // §2.16
                            {"IOwningEnumerable", 0, "T"},          // §4.13
                            {"IOwningEnumerator", 0, "T"},          // §4.13
                            {"IOwningAsyncEnumerable", 0, "T"},     // §4.13
                            {"IOwningAsyncEnumerator", 0, "T"},     // §4.13
                            {"OwningTaskCompletionSource", 0, "T"}, // §6.6
                            {"IOwningCollection", 0, "T"},          // §4.2
                            {"IOwningList", 0, "T"},                // §4.2
                        };
                    for (const auto& c : kNullDeclClassConstraints) {
                        if (first != c.name) continue;
                        // §send-back-#4305 fold-in: the table is hand-typed
                        // and the bounds check below (`c.slot <
                        // ref.genericArgs.size()`) would silently stop
                        // firing — no crash, no failing test — if a listed
                        // name's arity ever changed underneath it. Validate
                        // against the SAME authority (`builtinTypeArity`)
                        // every time this entry matches, so a future arity
                        // change fails loudly the first time any program
                        // (including this fix's own regression tests, which
                        // exercise all ten entries) uses the name.
                        // Every entry's declared arity must be a plain
                        // positive count (never `kNotBuiltin` == -1 or
                        // `kBuiltinTaskLike` == -2 — neither sentinel is
                        // meaningful for a name this table expects to carry
                        // a fixed `where <slot>: class` clause), and the
                        // slot must fall inside it.
                        int declaredArity = builtinTypeArity(c.name);
                        bool slotInRange =
                            declaredArity > 0 &&
                            c.slot < static_cast<std::size_t>(declaredArity);
                        if (!slotInRange) {
                            unhandledNullDeclClassConstraintSlot(
                                c.name, c.slot, declaredArity);
                        }
                        if (c.slot < ref.genericArgs.size() &&
                            c.slot < t.genericArgs.size()) {
                            TypeRef* carg = ref.genericArgs[c.slot];
                            std::string badDesc = owningElementBadDesc(carg);
                            if (!badDesc.empty()) {
                                // Render the WRITTEN argument spelling for
                                // the diagnostic. Mirrors argSpelling()
                                // (TypeResolution_Checks.cpp, anonymous
                                // namespace — not externally callable, and
                                // that file is held this cycle) at a scale
                                // too small to justify exposing it: this is
                                // string rendering for a message, not a
                                // second spelling of a classification
                                // decision (§6).
                                const ast::Type* argAst =
                                    t.genericArgs[c.slot].get();
                                std::string argName = "<type>";
                                if (argAst &&
                                    argAst->kind == ast::TypeKind::Named &&
                                    argAst->name) {
                                    argName.clear();
                                    for (std::size_t i = 0;
                                         i < argAst->name->parts.size();
                                         ++i) {
                                        if (i) argName += '.';
                                        argName += std::string(
                                            argAst->name->parts[i]);
                                    }
                                    // fix #10633 (§14.2 *Constraints* / §14.1
                                    // *Instantiation and its site*, v0.376):
                                    // the offending TYPE ARGUMENT is named
                                    // WITH its own type arguments — the
                                    // argument's type arguments are part of
                                    // its identity (§14.1), so `MyRec` cannot
                                    // tell the reader which instantiation
                                    // failed (`MyRec<int>` and `MyRec<string>`
                                    // are two DIFFERENT types). The head is
                                    // spelled as WRITTEN (so an imported
                                    // argument keeps its module), and the type
                                    // argument LIST comes from the tree's ONE
                                    // list speller (`spellTypeArgsSuffix`,
                                    // src/sema/TypeSpelling.hpp) — so the
                                    // argument's own nullability and its
                                    // other spellings are untouched, and only
                                    // the DROPPED type arguments are added
                                    // back.
                                    if (!argAst->genericArgs.empty() && carg &&
                                        carg->kind == TypeRef::Kind::Named) {
                                        argName += spellTypeArgsSuffix(carg);
                                    }
                                    if (argAst->nullable) argName += '?';
                                }
                                ctx_.diagnostics().report(
                                    Severity::Error, t.span.begin,
                                    std::string("type argument `") +
                                    argName +
                                    "` does not satisfy the constraint "
                                    "`where " + std::string(c.paramName) +
                                    ": class` (\xC2\xA7""14.2) \xE2\x80\x94 " +
                                    badDesc + " has no disposal obligation "
                                    "and cannot satisfy `" +
                                    std::string(c.name) + "<" +
                                    std::string(c.paramName) +
                                    ">`'s class-only owning-generic "
                                    "restriction (\xC2\xA7""14.4).");
                            }
                        }
                        break;
                    }
                }
                // fix #4318 (§14.2, v0.315): three more constraint kinds for
                // null-declaration builtin generics that #4305 deliberately left
                // out (different handling required):
                //
                // 1. `value` (Atomic/AtomicInteger): call checkOneConstraint with
                //    a synthesized GenericParamConstraint{kind="value"}.
                //
                // 2. `sendable` (Channel/ChannelSender): defer to
                //    checkSendableConstraintsLate via pendingSendableConstraints,
                //    exactly as checkOneConstraint's sendable arm does.
                //
                // 3. Self-referential `IComparable<K>` type bound
                //    (SortedDictionary/SortedSet): checkOneConstraint's `type`
                //    arm can't handle this (needs astBound/importedBound we lack);
                //    synthesize the IComparable bound with a bare parameter marker
                //    and call argSatisfiesTypeBound directly.
                //
                // Value-constraint table (§6.4).
                {
                    struct NullDeclValueConstraint {
                        std::string_view name;
                        std::size_t slot;
                        std::string_view paramName;
                    };
                    static constexpr NullDeclValueConstraint
                        kNullDeclValueConstraints[] = {
                            {"Atomic", 0, "T"},        // §6.4
                            {"AtomicInteger", 0, "T"}, // §6.4
                        };
                    for (const auto& c : kNullDeclValueConstraints) {
                        if (first != c.name) continue;
                        int declaredArity = builtinTypeArity(c.name);
                        bool slotInRange =
                            declaredArity > 0 &&
                            c.slot < static_cast<std::size_t>(declaredArity);
                        if (!slotInRange) {
                            // Cannot happen: builtinTypeArity is the authority.
                            break;
                        }
                        if (c.slot < ref.genericArgs.size() &&
                            c.slot < t.genericArgs.size()) {
                            TypeRef* arg = ref.genericArgs[c.slot];
                            const ast::Type* argAst = t.genericArgs[c.slot].get();
                            GenericParamConstraint item;
                            item.kind = "value";
                            checkOneConstraint(t.span.begin, c.paramName,
                                               item, argAst, arg, nullptr,
                                               nullptr);
                        }
                        break;
                    }
                }
                // stdlib §6.4 / spec §14.1 (issue #10986): `Atomic<T>`'s and
                // `AtomicInteger<T>`'s ELEMENT restriction, at EVERY
                // instantiation site.
                //
                // §6.4 restricts the element type to the cell-sized primitives
                // and says "Instantiating `Atomic<T>` with any type outside
                // that list … is a compile error"; §14.1 makes a NAMED type an
                // instantiation — "a constructed type in a field, local,
                // parameter, or return type annotation, in a base clause or
                // interface list, in a `where` bound, in a choice payload or
                // inline-array element type, in a type alias (§27.8), or as a
                // type argument of another constructed type is an
                // instantiation site, as are a `new` expression, …".
                //
                // This is the TYPE position: the annotation, the alias body,
                // the field and parameter types, the return type, a type
                // argument (`Chk<Atomic<Box<K>>>`) and `new Atomic<T>` all
                // spell the type as an `ast::Type` and are resolved HERE.
                //
                // The site is RECORDED, not decided: the pass that decides it
                // (`checkAtomicElementSites`) runs after every member type is
                // resolved, and it also decides the OPEN sites — an element
                // that is a type parameter of the enclosing generic — at each
                // instantiation that binds it (§3.6 rule 2). The #647
                // `new Atomic<T>(…)` check that used to be the ONLY reader of
                // the rule is gone: this is now the ONE place the rule is
                // asked (the #1463 name-list-skew lesson).
                //
                // A USER-declared `class Atomic<T>` never reaches this arm: it
                // resolves to a TypeSymbol in scope, so the builtin branch is
                // not taken (§2.2 — a user declaration wins the bare name).
                if ((first == "Atomic" || first == "AtomicInteger") && ok &&
                    !ref.genericArgs.empty() && ref.genericArgs[0]) {
                    recordAtomicElementSite(
                        t, ref.genericArgs[0],
                        first == "Atomic" ? AtomicFamily::Atomic
                                          : AtomicFamily::AtomicInteger);
                }
                // Sendable-constraint table (§6.9/§30.15).
                {
                    struct NullDeclSendableConstraint {
                        std::string_view name;
                        std::size_t slot;
                        std::string_view paramName;
                    };
                    static constexpr NullDeclSendableConstraint
                        kNullDeclSendableConstraints[] = {
                            {"Channel", 0, "T"},         // §30.15
                            {"ChannelSender", 0, "T"},   // §30.15
                        };
                    for (const auto& c : kNullDeclSendableConstraints) {
                        if (first != c.name) continue;
                        int declaredArity = builtinTypeArity(c.name);
                        bool slotInRange =
                            declaredArity > 0 &&
                            c.slot < static_cast<std::size_t>(declaredArity);
                        if (!slotInRange) {
                            // Cannot happen: builtinTypeArity is the authority.
                            break;
                        }
                        if (c.slot < ref.genericArgs.size()) {
                            TypeRef* arg = ref.genericArgs[c.slot];
                            const ast::Type* argAst =
                                c.slot < t.genericArgs.size()
                                    ? t.genericArgs[c.slot].get()
                                    : nullptr;
                            // argName is only used in diagnostics; the late pass
                            // checkSendableConstraintsLate produces the specific
                            // message. argSpelling (TypeResolution_Checks.cpp) also
                            // returns "<type>" for a resolved TypeRef with no AST
                            // node, so use that for consistency.
                            //
                            // fix #10633 (§14.2 *Constraints* / §14.1
                            // *Instantiation and its site*, v0.376): the
                            // offending TYPE ARGUMENT is named by the type
                            // it IS — its own name with its type arguments
                            // — because the type arguments are part of its
                            // identity (§14.1: `Holder<int>` and
                            // `Holder<string>` are two DIFFERENT types) and
                            // because a HEAD alone can name a type that is
                            // not the argument at all: the first written
                            // part of an IMPORTED name is the MODULE
                            // (`Other2.Box` is a type; `Other2` is not).
                            //
                            // The NAME is the WRITTEN path (an imported or
                            // nested type keeps the qualifier that says
                            // which type it is) and an ALIAS is spelled by
                            // its EXPANSION (§27.8); the type-argument LIST
                            // is the tree's ONE list speller
                            // (`spellTypeArgsSuffix`, src/sema/TypeSpelling.hpp)
                            // read from the resolved reference. The speller
                            // is the tree's ONE for this spelling
                            // (`spellConstraintTypeArgument`, same header),
                            // so the three §14.2 arms cannot drift.
                            const std::string argName =
                                spellConstraintTypeArgument(argAst, arg);
                            // fix #5998 item 4 (§14.2 "A type parameter as
                            // the type argument", case 1, v0.355): the
                            // argument is a TYPE PARAMETER, so the constraint
                            // is decided AT THIS SITE by the parameter's own
                            // constraints — a derived property is guaranteed
                            // only by the parameter carrying the same
                            // constraint. The pending replay below would
                            // instead ask the §30.14 computation about the
                            // parameter ITSELF, which is not a type at all:
                            // it rejects the extension head `extension
                            // Channel<T> where T: sendable` (whose block
                            // parameter IS constrained — §26.4) and the class
                            // body `class Box<T> where T: sendable { … c:
                            // Channel<T> … }` — both FALSE rejections.
                            //
                            // The message is the pending replay's own, so the
                            // diagnostic a reader sees is unchanged: same
                            // text, same site.
                            if (argAst && isGenericParamRef(*argAst, scope)) {
                                if (!paramCarriesConstraint(
                                        argAst->name->parts.front(),
                                        "sendable")) {
                                    ctx_.diagnostics().report(
                                        Severity::Error, t.span.begin,
                                        std::string("type argument `") +
                                        argName +
                                        "` does not satisfy the constraint "
                                        "`where " + std::string(c.paramName) +
                                        ": sendable` (§14.2)");
                                }
                                break;
                            }
                            ctx_.addPendingSendableConstraint(
                                SemaContext::PendingSendableConstraint{
                                    t.span.begin,
                                    std::string(c.paramName),
                                    argName,
                                    arg});
                        }
                        break;
                    }
                }
                // Self-referential IComparable-bound table (§4.17/§4.18).
                {
                    struct NullDeclSelfRefConstraint {
                        std::string_view name;
                        std::size_t slot;
                        std::string_view paramName;
                    };
                    static constexpr NullDeclSelfRefConstraint
                        kNullDeclSelfRefConstraints[] = {
                            {"SortedDictionary", 0, "K"}, // §4.17
                            {"SortedSet", 0, "T"},       // §4.18
                        };
                    for (const auto& c : kNullDeclSelfRefConstraints) {
                        if (first != c.name) continue;
                        int declaredArity = builtinTypeArity(c.name);
                        bool slotInRange =
                            declaredArity > 0 &&
                            c.slot < static_cast<std::size_t>(declaredArity);
                        if (!slotInRange) {
                            // Cannot happen: builtinTypeArity is the authority.
                            break;
                        }
                        if (c.slot < ref.genericArgs.size() &&
                            c.slot < t.genericArgs.size()) {
                            TypeRef* arg = ref.genericArgs[c.slot];
                            // Synthesize IComparable bound: build a TypeRef for
                            // IComparable<K> where K is a bare parameter marker.
                            // A bare marker is Named with declaration=nullptr;
                            // argSatisfiesTypeBound identifies it by kind+decl,
                            // not by name.
                            //
                            // fix-forward #5424: both TypeRefs are allocated
                            // from the context, NOT on the stack. The Named
                            // arm DEFERS the failure below (the key class may
                            // be declared after this use, so its base list is
                            // still empty here), and the deferred entry keeps a
                            // raw `bound` pointer that recheckDeferredTypeBounds
                            // dereferences after this frame is long gone. Stack
                            // storage made that a dangling read: the recheck saw
                            // a recycled stack slot, so `genericArgs` came back
                            // as garbage (MEASURED: 1 element at defer time,
                            // 17590550462694 at recheck) and the recheck
                            // reported the very §14.2 violation the deferral
                            // exists to re-adjudicate — the declaration-order
                            // dependence #5424 names. makeTypeRef storage is
                            // stable for the context's lifetime, which is what
                            // DeferredTypeBoundFailure's `arg`/`bound` pointers
                            // already assume.
                            TypeRef* bareMarker = ctx_.makeTypeRef();
                            bareMarker->kind = TypeRef::Kind::Named;
                            bareMarker->declaration = nullptr;
                            TypeRef* iComparableBound = ctx_.makeTypeRef();
                            iComparableBound->kind = TypeRef::Kind::Named;
                            iComparableBound->declaration =
                                ctx_.builtinInterfaceSym("IComparable");
                            iComparableBound->genericArgs.push_back(
                                bareMarker);
                            // fix #10633 (§14.2 *Constraints* / §14.1
                            // *Instantiation and its site*, v0.376): the
                            // offending TYPE ARGUMENT is named by the type
                            // it IS — `IComparable<Ord>`, not `IComparable`
                            // — because the type arguments are part of its
                            // identity (§14.1: an instantiation is the
                            // constructed type obtained by substituting type
                            // arguments for its type parameters):
                            // `IComparable<Ord>` and `IComparable<string>`
                            // are two DIFFERENT instantiations, and the head
                            // name alone cannot tell the reader which one
                            // failed.
                            //
                            // The NAME is the WRITTEN path (an imported or
                            // nested type keeps the qualifier that says
                            // which type it is) and an ALIAS is spelled by
                            // its EXPANSION (§27.8); the type-argument LIST
                            // is the tree's ONE list speller
                            // (`spellTypeArgsSuffix`, src/sema/TypeSpelling.hpp)
                            // read from the resolved reference. The speller
                            // is the tree's ONE for this spelling
                            // (`spellConstraintTypeArgument`, same header),
                            // so the three §14.2 arms cannot drift.
                            const std::string argName =
                                spellConstraintTypeArgument(
                                    t.genericArgs[c.slot].get(), arg);
                            // For primitives: use the same authority as
                            // checkOneConstraint's type arm
                            // (primitiveConformsToBuiltinInstanceIface).
                            // For Named types: use argSatisfiesTypeBound.
                            if (arg && arg->kind == TypeRef::Kind::Primitive) {
                                if (primitiveConformsToBuiltinInstanceIface(
                                        arg->primitive, "IComparable",
                                        iComparableBound->genericArgs) ==
                                    PrimBuiltinIfaceConformance::Rejects) {
                                    ctx_.diagnostics().report(
                                        Severity::Error, t.span.begin,
                                        std::string("type argument `") +
                                        argName +
                                        "` does not satisfy the constraint "
                                        "`where " +
                                        std::string(c.paramName) +
                                        ": IComparable<" +
                                        std::string(c.paramName) +
                                        ">` (§14.2)");
                                }
                            } else if (arg && arg->declaration) {
                                // fix-forward #10112 (§14.2 *Type-parameter
                                // bounds*, v0.361): the bound is `IComparable<
                                // <the parameter>>` — OPEN, its argument
                                // still naming an enclosing type parameter —
                                // so the walk may only satisfy it at the
                                // FIRST instantiation of `IComparable` in the
                                // candidate's conformance chain (see
                                // `sema/OpenTypeBound.hpp`).
                                const bool boundIsOpen =
                                    ::bezel::sema::typeBoundIsOpen(
                                        iComparableBound);
                                if (!::bezel::sema::argSatisfiesTypeBound(
                                        arg, iComparableBound, &ctx_,
                                        boundIsOpen)) {
                                    // Defer: same as checkOneConstraint's type
                                    // arm for unresolved base lists.
                                    // per spec §4.18 / §14.2 (v0.315): spell the
                                    // bound as IComparable<paramName>, not the bare
                                    // "IComparable" (issue #5423).
                                    deferredTypeBoundFailures_.push_back(
                                        DeferredTypeBoundFailure{
                                            t.span.begin,
                                            std::string(c.paramName),
                                            "IComparable<" + std::string(c.paramName) + ">",
                                            argName,
                                            arg,
                                            iComparableBound,
                                            boundIsOpen});
                                }
                            }
                        }
                        break;
                    }
                }
                // §3.6 / §8.3 (v0.158, #1338): record a hash-container key /
                // element instantiation (`Dictionary`/`OwningDictionary` key K,
                // `Set`/`OwningSet` element T) so checkHashContainerKeys can
                // verify — after all member types are resolved — that it is
                // hashable. Deferred (not checked inline) because a
                // record key's auto-hashable property depends on the
                // record's own members, which may resolve after this site.
                std::string_view hashRole;
                if (first == "Set" || first == "OwningSet")
                    hashRole = "element";
                else if (first == "Dictionary" || first == "OwningDictionary" ||
                         // stdlib §4.20: `Counter<K> where K: hashable`.
                         first == "Counter")
                    hashRole = "key";
                // fix #2742 (§3.6 rule 2 / §14.1, v0.306): apply the #2713
                // MISATTRIBUTION guard here too. `checkHashContainerKeys`'
                // Pass 2 recovers this site's bare parameter NAME and resolves
                // it against `s.enclosingType->genericParams`; when a generic
                // METHOD shadows an enclosing type parameter
                // (`class Box<T>` + `method M<T>()`, which nothing forbids),
                // the recorded `T` is the METHOD's and the check runs against
                // `Box`'s — a different binding. MEASURED as a false reject:
                // `Box2742<NoEq2742>` calling `M2742<int>()` over a body
                // holding `new Set<T>()` was rejected naming `NoEq2742`, while
                // the `Set`'s actual element type is the method's `int`.
                // (The reverse direction — an ill-formed method binding
                // admitted because the enclosing one is fine — is the same
                // misattribution and is closed by the same guard; the residual
                // "generic-method bindings are never re-checked at all" is
                // #2736(a), and a false reject is strictly worse than carrying
                // it, per #2713's own recorded trade-off.)
                if (!hashRole.empty() && !ref.genericArgs.empty() &&
                    !(isBareGenericParamBinding(
                          ref.genericArgs[0],
                          ref.genericArgs[0] ? ref.genericArgs[0]->astNode
                                             : nullptr) &&
                      nameBoundByCurrentMethod(ref.genericArgs[0]->headName())))
                    hashContainerSites_.push_back(
                        {first, hashRole, ref.genericArgs[0], &t,
                         currentOuterType_});  // #1384: for per-instantiation check
                // §28.11 / §15.3 (#3775): record every element-category slot
                // the move-only row covers so checkElementCategoryInstantiations
                // can reject it — after all member types are resolved, exactly
                // like the hashContainerSites_ site above — if the bound is an
                // owning inline array or an owning-classified choice. See
                // moveOnlyElementSites_'s comment for exactly which slots these
                // are and why the owning family's already-checked owned slot
                // (OwningArray/OwningLinkedList/OwningSet/OwningStack/
                // OwningQueue's sole slot, OwningDictionary's VALUE slot) is
                // excluded.
                {
                    // {generic-arg index, spelled slot name}
                    std::vector<std::pair<std::size_t, std::string_view>>
                        categorySlots;
                    if (first == "Array" || first == "LinkedList" ||
                        first == "Set" || first == "Stack" ||
                        first == "Queue" || first == "SortedSet") {
                        categorySlots.push_back({0, "T"});
                    } else if (first == "Dictionary" ||
                               first == "SortedDictionary") {
                        categorySlots.push_back({0, "K"});
                        categorySlots.push_back({1, "V"});
                    } else if (first == "OwningDictionary" ||
                               // stdlib §4.20: the key regime is
                               // `Dictionary`'s; the counts are `int`.
                               first == "Counter") {
                        categorySlots.push_back({0, "K"});
                    }
                    for (const auto& slot : categorySlots) {
                        if (slot.first >= ref.genericArgs.size()) continue;
                        // fix #2742 (sibling, same mechanism):
                        // `checkElementCategoryInstantiations`' Pass 2 resolves
                        // this site's bare parameter name against the ENCLOSING
                        // TYPE's params exactly as the hash-container Pass 2
                        // does, so it carries the identical #2713
                        // misattribution when a generic METHOD shadows the
                        // name. This recorder was one of the two that never got
                        // the guard; it now asks the same shared predicate.
                        const TypeRef* el = ref.genericArgs[slot.first];
                        if (isBareGenericParamBinding(
                                el, el ? el->astNode : nullptr) &&
                            nameBoundByCurrentMethod(el->headName()))
                            continue;
                        moveOnlyElementSites_.push_back(
                            {first, slot.second, ref.genericArgs[slot.first],
                             &t, currentOuterType_});
                    }
                }
                // §14.4 / §15.3 (#3794): OwningBuffer<T>/Span<T>/ReadOnlySpan<T>
                // are an EXCEPTION to §28.11's element-slot-policy table — they
                // admit T to be value-typed in general — but the §14.4 exception
                // itself STILL rejects the §15.3 move-only value type kinds
                // (owning inline arrays `[N owned]T` / `[N owned]T?`, and
                // owning-classified choices, §35.4). #3775 deliberately deferred
                // these three to a separate fix because their admission rule
                // differs (value-typed T is otherwise legal) and the diagnostic
                // cites §14.4 not §28.11. The check is INLINE here for the
                // concrete-bound case (Pass 1 of the two-pass shape, exactly
                // like checkElementCategoryInstantiations's Pass 1 — the
                // predicate answers false for a bare generic parameter without
                // recording it, so Pass 2 only needs to walk bare-param sites).
                //
                // A bare generic parameter of the ENCLOSING type (e.g.
                // `field: OwningBuffer<T>` inside `class H<T>`) is recorded for
                // Pass 2 re-check, with the same shadowing guard as the
                // OwningElementSite recorder above: a generic METHOD may declare
                // a parameter of the same name (`class H<T> { method M<T>() }`),
                // and that name inside the method body denotes the METHOD's
                // parameter whose bindings `instantiations_` knows nothing
                // about. Recording it as the enclosing type's would falsely
                // reject a legal program — the OwningElementSite recorder has
                // the same guard; reusing its shape keeps the two sites
                // consistent.
                if (first == "OwningBuffer" || first == "Span" ||
                    first == "ReadOnlySpan" ||
                    first == "ArraySpan" || first == "ReadOnlyArraySpan") {
                    if (!ref.genericArgs.empty()) {
                        TypeRef* el = ref.genericArgs[0];
                        const char* moveOnlyKind = nullptr;
                        if (common::isMoveOnlyValueType(el, ctx_,
                                                        moveOnlyKind)) {
                            // Concrete move-only T → reject inline. fix #3796
                            // (§3.6 rule 2 / §14.4): prefer the offending TYPE-
                            // ARGUMENT's source location (`el->astNode`) over
                            // the enclosing annotation site's, matching the
                            // checkHashContainerKeys / checkElementCategory-
                            // Instantiations pattern. Falls back to `t.span`
                            // if the elRef has no AST node.
                            SourceLocation diagLoc;
                            if (el && el->astNode &&
                                el->astNode->span.begin.line != 0)
                                diagLoc = el->astNode->span.begin;
                            else
                                diagLoc = t.span.begin;
                            ctx_.diagnostics().report(
                                Severity::Error, diagLoc,
                                std::string("`") + std::string(first) +
                                "` cannot use " +
                                std::string(moveOnlyKind) +
                                " as its T type argument "
                                "(\xC2\xA7""14.4 / \xC2\xA7""15.3) \xE2\x80\x94 "
                                "the OwningBuffer/Span/ReadOnlySpan exception "
                                "still rejects move-only value types, both "
                                "kinds of \xC2\xA7""15.3: the owning inline "
                                "arrays and the owning-classified choices "
                                "(\xC2\xA7""35.4)");
                        } else if (isRuntimeManagedReferenceType(el)) {
                            // fix #4679 / §4.14 / §4.15 (v0.307, last §4.14/
                            // §14.4 reject case from the issue's enumeration —
                            // `l4_14_0013` "OwningBuffer<string> is
                            // admitted"): the OwningBuffer/Span/ReadOnlySpan/
                            // ArraySpan/ReadOnlyArraySpan exception admits T
                            // as either class-typed (with ownership
                            // semantics) or value-typed (with plain value
                            // semantics) — but the exception's own first
                            // clause EXCLUDES the runtime-managed reference
                            // types (`string`, function types, §28.9). Those
                            // types have no disposal obligation, so the
                            // "owning" semantics add nothing; collections of
                            // them belong in borrowing form (`Array<string>`,
                            // `Array<T -> R>`), not in OwningBuffer. Reject
                            // inline with `not admitted` wording per the
                            // spec's phrasing at §4.14 *What is not admitted*.
                            // Same source-location preference as the move-only
                            // arm.
                            SourceLocation diagLoc;
                            if (el && el->astNode &&
                                el->astNode->span.begin.line != 0)
                                diagLoc = el->astNode->span.begin;
                            else
                                diagLoc = t.span.begin;
                            std::string_view what =
                                (el->kind == TypeRef::Kind::Function)
                                    ? std::string_view(
                                          "a function type")
                                    : std::string_view("`string`");
                            ctx_.diagnostics().report(
                                Severity::Error, diagLoc,
                                std::string("`") + std::string(first) +
                                "` does not admit " +
                                std::string(what) +
                                " as its T type argument (\xC2\xA7""4.14"
                                " / \xC2\xA7""14.4 \xE2\x80\x94 What is not "
                                "admitted, v0.307) \xE2\x80\x94 runtime-managed"
                                " reference types have no disposal obligation"
                                " (§28.9), so the OwningBuffer/Span/ArraySpan"
                                " owning semantics add nothing; collect them"
                                " in borrowing form (`Array<string>`, "
                                "`Array<T -> R>`) instead");
                        } else if (el && !el->declaration &&
                                   el->kind == TypeRef::Kind::Named &&
                                   el->astNode && el->astNode->name &&
                                   el->astNode->name->parts.size() == 1 &&
                                   currentOuterType_) {
                            // Bare generic parameter of the enclosing type →
                            // record for Pass 2 recheck.
                            // Same method-shadowing guard as the
                            // OwningElementSite recorder immediately above: a
                            // generic method may declare a parameter of the
                            // same name, and that name inside the method body
                            // denotes the METHOD's parameter whose bindings
                            // `instantiations_` knows nothing about. fix #2742
                            // made that one shared predicate.
                            if (!nameBoundByCurrentMethod(
                                    el->astNode->name->parts.front())) {
                                owningBufferSpanMoveOnlySites_.push_back(
                                    {first,
                                     std::string(
                                         el->astNode->name->parts.front()),
                                     &t, currentOuterType_});
                            }
                        }
                    }
                }
                // §16.5 / issue #922: Range<T> is a compiler-intrinsic record.
                // An explicit annotation `Range<int>` must resolve to the SAME
                // TypeRef shape as the inferred form `var r := 1..5` — both
                // must have declaration = ctx_.builtinClassSym("Range") so that
                // isRangeType() / .Start/.End member access / for-in-over-Range
                // codegen in LlvmBackend_Stmts.cpp recognise annotated Ranges
                // identically to inferred ones.  SemaContext::builtinClassSym
                // caches the pointer so this and ExprTC::builtinClassSym return
                // the same object, preserving pointer-equality guards.
                if (first == "Range") {
                    ref.declaration = ctx_.builtinClassSym("Range");
                    // fix #3247 / §16.3 (v0.277): `Range<T>`'s T is restricted
                    // by the compiler to the integer types and `char`. The
                    // annotation site is the FIRST place a non-integer T is
                    // visible — the range expression (which the inferred form
                    // requires) is in ExprTypecheck_Exprs.cpp's visitExpr.
                    // Reject at the annotation site so the user sees the §16.3
                    // diagnostic at the type, not at every range expression
                    // that uses the type. The generic arg has already been
                    // resolved at this point (the `for (auto& arg : ref.genericArgs)`
                    // walk above processes each), so the predicate reads the
                    // post-resolution TypeRef. An unresolved T (a forward
                    // reference) keeps the predicate's null-tolerant contract:
                    // an Error-typed arg is not the compiler's concern at
                    // this site, and the downstream use will re-error.
                    if (!ref.genericArgs.empty() &&
                        !isValidRangeElementType(ref.genericArgs[0])) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("`Range<T>` requires T to be one of "
                                        "the integer types or `char` \xe2\x80\x94 "
                                        "got `") +
                                rangeElementTypeName(ref.genericArgs[0]) +
                                "` (\xc2\xa7""16.3)");
                    }
                }
                // §10.5 / stdlib: `Ptr<T>` — pin declaration to the synthesized
                // builtin so isAdmissibleComponentType (#3327) and any future
                // identity-based builtin predicates (the Range/Buffer pattern)
                // see the same TypeRef as the inferred form. Mirrors the
                // Range<T> binding immediately above.
                if (first == "Ptr") {
                    ref.declaration = ctx_.builtinClassSym("Ptr");
                    // §32.12 clause 1 (v0.370): the pointee gate, at EVERY
                    // `Ptr<T>` instantiation site — not only at the FFI
                    // boundary. The site is RECORDED here and DECIDED in the
                    // one deferred pass (`checkPtrPointeeSites`), which runs
                    // after every member type is resolved: the pointee set
                    // is a DERIVED property of the pointee's own fields
                    // (§32.13 clause 1), so deciding here would read a later
                    // record's fields before they exist and the answer would
                    // depend on the order of the declarations.
                    if (!ref.genericArgs.empty())
                        recordPtrPointeeSite(t, ref.genericArgs[0]);
                }
                // per §2.5 / #1357: DateOnly and TimeOnly are value-type builtins
                // (stored as i32). Like DateTime/TimeSpan/Guid they keep
                // declaration=null here so that lowerNew()'s `if (!rt->declaration)`
                // gate at LlvmBackend_Exprs.cpp fires for `new DateOnly(...)`/
                // `new TimeOnly(...)`. The ownership tracker recognises them via
                // Path B (name-string comparison) in Ownership.cpp.
                //
                // #1115 / §2.8–§2.9 / #975: the auto-imported builtin generic
                // interfaces IComparable<T> / IEquatable<T> / IEqualityComparer<T>
                // get a REAL synthesized Interface TypeSymbol (with their contract
                // members) attached as the declaration, so they lower as ordinary
                // heap interface references through the user-interface itable path
                // — usable as a field/parameter/return/local value type, not just
                // a `where` bound. The arity check above (still) diagnoses wrong
                // arity; this only attaches the declaration when name+arity valid.
                // stdlib §2.19 / §11.8 (v0.176, #807) covers the static-
                // abstraction members of that set (INumber/ISteppable/
                // IParsable): they get a real synthesized Interface TypeSymbol
                // so `: INumber<Meters>` conformance and `where T: INumber<T>`
                // bounds resolve to a declaration whose (static) member
                // signatures drive the §11.8 conformance check and T.Member
                // dispatch.
                // #2776: the set now lives in ONE place
                // (SemaContext::isSynthesizedBuiltinInterfaceName) because the
                // module loader must recognise exactly the same names to give
                // an IMPORTED occurrence the same identity.
                if (SemaContext::isSynthesizedBuiltinInterfaceName(first)) {
                    ref.declaration = ctx_.builtinInterfaceSym(first);
                }
                return;
            }
        }
        // §2.2 v0.164 / #1365: bare-name collision — two or more imported modules
        // export a type with this (name, arity). Using it unqualified is a
        // compile error; the fix is a module-qualified name or an import
        // alias (§2.2). fix #5172 (§2.2, v0.310): the key is the PAIR
        // (name, arity), not the bare name — two imports exporting `Counter`
        // (arity 0) and `Counter<T>` (arity 1) are NOT ambiguous; only
        // collisions at the same (name, arity) are the §2.2 collision. The
        // reference's arity is `t.genericArgs.size()`; for a bare reference
        // (arity 0) we check (first, 0).
        std::size_t refArityForAmbiguity = t.genericArgs.size();
        auto ambiguousIt = ambiguousImportNames_.find(
            std::make_pair(std::string(first), refArityForAmbiguity));
        if (ambiguousIt != ambiguousImportNames_.end()) {
            // fix #7096 (§2.2, v0.343): §2.2 requires the collision
            // diagnostic to cite BOTH ORIGINS — "When two imported modules
            // export the same public name, the bare name is ambiguous: using
            // it unqualified is a compile error citing both origins; the fix
            // is qualification (full module name or alias)". The origin
            // modules are read from the collision table, which the import
            // loop fills with them (TypeResolution.cpp); they are already
            // sorted and deduplicated there, so the text does not depend on
            // the order the imports were visited in. The wording and the
            // origin list are the chain-head collision site's (#7083), so the
            // two sites read as one rule.
            ctx_.diagnostics().report(
                Severity::Error, t.span.begin,
                std::string("bare name `") + std::string(first) +
                (refArityForAmbiguity == 0
                     ? std::string("")
                     : std::string("<") +
                           std::to_string(refArityForAmbiguity) + ">") +
                "` is ambiguous: imported modules " +
                citeOriginModules(ambiguousIt->second) +
                " export a type with this name and arity; qualify it via a "
                "module-qualified name or an import alias (\xC2\xA7""2.2)");
            ref.kind = TypeRef::Kind::Error;
            return;
        }
        // fix #6425 (§2.7 rule 1, §11.3, §11.6, §21.10, v0.338): a MULTI-PART
        // spelling whose head is a §21.10 LOCAL type's name.
        //
        // THE RULE. §2.7 rule 1 is "leftmost-first and type-wins": "Resolve the
        // leftmost segment `A` as a bare name: local scope, then the enclosing
        // type's accessible members … then the current module's declarations,
        // then unambiguous imported bare names … then import aliases. If `A`
        // resolves to a *type*, the rest of the chain resolves against that type
        // (nested type, enum constant, static member — each segment in turn)."
        // §21.10 puts a local type in "the current module's declarations": a
        // local type's name "is in scope from its declaration statement to the
        // end of the innermost enclosing statement block", and within its scope
        // "the name is an ordinary type reference in body positions". §11.3 is
        // what makes a nested type a MEMBER of the type that declares it, and it
        // says in so many words that "a local record's own body may itself
        // contain §11.6 nested member types, which follow their own rules" —
        // and §11.6's rule is that such a type "is referenced from outside as
        // `Outer.Nested`". So `Inner.Box` is an ordinary rule-1 chain with a
        // local-type head, and the segments after it descend through
        // `Inner`'s own members exactly as §11.6's do.
        //
        // THE DEFECT, and why it is a lookup-path gap rather than a missing
        // registration. fix #6411 registered a local type's nested types — the
        // §11.3 loop at this file's §21.10 arm — and that is what makes the
        // BARE spelling work. What the multi-part path lacks is the HEAD. A
        // local type is registered in `ctx_.module()->children` (the §21.10 arm
        // below) and in no `Scope` at all — `lookupBareTypeName` walks the Scope
        // chain and never reads module children, so the only rule-1 source that
        // can see a local type is the module-children fallback in this
        // function's `!sym` block, and that fallback is gated on
        // `t.name->parts.size() == 1`. A multi-part spelling therefore had no
        // path to a local type at all: `lookupName(first, scope)` walked the
        // Scope chain, found nothing, and every qualified spelling of a local
        // type's nested type was rejected as "unresolved type name `Inner`" — a
        // diagnostic that blames the CHAIN HEAD, which §2.7 rule 1 had already
        // resolved as a bare name elsewhere in the same body (`new Inner()`
        // compiles), and never names the segment that actually failed. MEASURED
        // on this branch's base: a local `record Inner` with `public record Box(W:
        // int);`, referenced as `new Inner.Box(7)` from the enclosing method's
        // body and as `Inner.Box` inside `Inner`'s own member body, both
        // rejected with "unresolved type name `Inner`".
        //
        // WHAT THIS ADDS, and why it is an admission and not a loosening. This
        // block can only ever set `sym` to a TypeSymbol whose name IS the head
        // and whose recorded block extent CONTAINS this reference — the same
        // `localScopeEndOffset` test the single-part fallback applies, so §21.10's
        // two-methods rule ("Two different methods may each declare `record
        // Row(…)`: the names never meet, and the types are distinct") holds here
        // too and a sibling method's local type is never reached. The segments
        // after the head are then resolved by the UNCHANGED §11.3 descent loop
        // below, which reports "type `Inner` has no nested type named `X`
        // (§11.3)" for a segment that is not there — a segment-accurate
        // diagnostic in place of the head-accurate one it replaces.
        //
        // POSITION. This block sits BEFORE the import-alias arm and before
        // rule 2's module-prefix match below, because §2.7 ranks the current
        // module's declarations above both: a head that names an in-extent
        // local type is a rule-1 answer, and placing it later would let an
        // import alias or an imported module of the same name take a head §2.7
        // gives to the local type.
        //
        // ⚠ MEMBER SIGNATURES ARE DELIBERATELY NOT REACHED HERE. §21.10 "The
        // name may not appear in any member signature of an enclosing or sibling
        // declaration — parameter, return, field/property/indexer,
        // generic-constraint, or base/interface positions of the enclosing
        // method itself, or of any member of any type declared outside the local
        // type". That rule is the member-signature arm further down, and it is
        // stated there for a single-part name; a qualified `Inner.Box` in one of
        // those positions is REJECTED today and stays rejected by this guard,
        // which is the conservative direction — admitting it is a different
        // change with its own diagnostic, and this one is a reachability fix.
        if (ctx_.module() && t.name->parts.size() > 1 &&
            !(inMemberSignature_ && !inLocalTypeMembers_)) {
            for (Symbol* child : ctx_.module()->children) {
                auto* ts = dynamic_cast<TypeSymbol*>(child);
                if (!ts || ts->name != first) continue;
                // Same in-extent test as the single-part fallback further down,
                // and the same conservative reading of a zero recorded end: the
                // extent was not tracked for that declaration, so it counts as
                // visible rather than falsely rejecting a valid program.
                if (ts->isLocalType && ts->localScopeEndOffset &&
                    t.span.begin.offset > ts->localScopeEndOffset)
                    continue;
                // Set `sym` and leave the `if (!sym)` below, rather than
                // returning: §2.7 rule 1 says the REST of the chain resolves
                // against this type, and that descent is the §11.3 loop after
                // this whole block. Returning here would answer `Inner.Box`
                // with `Inner` and drop the segment.
                sym = ts;
                break;
            }
        }
        if (!sym) {
        // §2.2 v0.164 / §2.7 / #1365: import-alias resolution in type position.
        // `Alias.TypeName[.Nested...]` where `Alias` is an import alias.
        // Per §2.7 rule 1 this is checked before module-prefix matching.
        if (!importAliases_.empty()) {
            auto aliasIt = importAliases_.find(std::string(first));
            if (aliasIt != importAliases_.end()) {
                const std::string& modName = aliasIt->second;
                if (t.name->parts.size() < 2) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("`") + std::string(first) +
                        "` is an import alias; use `" + std::string(first) +
                        ".TypeName` to name a type from that module (\xC2\xA7""2.2)");
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
                std::string_view typeName = t.name->parts[1];
                const auto* exported = ctx_.importedTypesOf(modName);
                TypeSymbol* tsymAlias = nullptr;
                if (exported) {
                    // fix #10485 (§2.2 / §2.8.3 rule 3, v0.361): the arity the
                    // reference fixes selects among the module's EXPORTED types
                    // of that NAME — the qualified spelling applies the same
                    // §2.2 rule the bare spelling applies, and the SAME helper
                    // the expression position applies
                    // (`selectExportedTypeByArity`, sema/QualifiedTypeArity.hpp).
                    //
                    // A.5: the type-argument list belongs to the LAST segment
                    // of the qualified name, so a name with further nested
                    // segments after this one fixes arity 0 for THIS type.
                    const std::size_t segArity =
                        t.name->parts.size() == 2 ? t.genericArgs.size() : 0;
                    tsymAlias = selectExportedTypeByArity(*exported, typeName,
                                                          segArity);
                }
                if (!tsymAlias) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("module `") + modName +
                        "` has no public type `" + std::string(typeName) +
                        "` (\xC2\xA7""2.2)");
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
                // Walk remaining parts as nested types (§11.3).
                for (std::size_t pi = 2; pi < t.name->parts.size(); ++pi) {
                    std::string_view part = t.name->parts[pi];
                    // per §11.6 (v0.340): no type name passes through a
                    // generic enclosing segment, alias-qualified included.
                    if (reportGenericEnclosingSegment(ctx_.diagnostics(), t,
                                                      tsymAlias, part)) {
                        ref.kind = TypeRef::Kind::Error;
                        return;
                    }
                    TypeSymbol* inner = nullptr;
                    for (Symbol* m : tsymAlias->members) {
                        if (auto* nt = dynamic_cast<NestedTypeSymbol*>(m)) {
                            if (nt->name == part && nt->type) {
                                inner = nt->type;
                                break;
                            }
                        }
                    }
                    if (!inner) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("type `") + std::string(tsymAlias->name) +
                            "` has no nested type `" + std::string(part) +
                            "` (\xC2\xA7""11.3)");
                        ref.kind = TypeRef::Kind::Error;
                        return;
                    }
                    tsymAlias = inner;
                }
                // fix #10485 (§2.2 / §14.1 / Appendix C.1, v0.361): a type
                // reference supplies EXACTLY the declared number of type
                // arguments — the rule the BARE spelling applies, with the
                // SAME text, so the two spellings cannot disagree. The list
                // belongs to the LAST segment (A.5), so this is the type the
                // check is against; a TYPE position is never §22.12's
                // static-member receiver, so that branch cannot fire here.
                //
                // The reference still resolves — the bare spelling's own
                // arity error resolves the reference too — so the ref is
                // built exactly as it is on the matching path.
                checkQualifiedTypeArity(ctx_.diagnostics(), t.span, tsymAlias,
                                        t.genericArgs.size(),
                                        /*asStaticMemberReceiver=*/false);
                ref.kind = TypeRef::Kind::Named;
                ref.declaration = tsymAlias;
                for (const auto& ga : t.genericArgs) {
                    if (!ga) continue;
                    ref.genericArgs.push_back(resolveType(*ga, scope));
                }
                // fix #11440 (§14.1 / §14.2 / §2.2 / §2.7 rule 2, v0.377):
                // the IMPORT-ALIAS spelling is the same reference as the bare
                // one (§2.2: "the alias is an additional qualifier, not a
                // rename"; §2.7 rule 2: "a qualified name denotes the same
                // entity as the bare one"), so the instantiation site's
                // §14.2 constraint check is asked here too, through the SAME
                // helper the bare spelling uses.
                checkInstantiationSite(t, tsymAlias, ref.genericArgs, scope);
                return;
            }
        }
        // §2.7 rule 2 / #1365: module-prefix resolution in type position.
        // Try each prefix of the dotted name (longest-first) against imported
        // module names. The remaining parts then resolve as type + nested types.
        // Only fires when the context has loaded imports (ctx_.hasImports()).
        //
        // fix #10540 (§2.7 rule 2, v0.361): the rule names TWO sources for
        // the matched prefix — "an imported module's full name (OR THE
        // CURRENT MODULE'S)" — and the compiler honoured only the imported
        // one, so the current module's own name was never a matchable prefix.
        // A module cannot import itself (§2.8.1 rule 4), so the spelling the
        // rule names could never reach `sourceImports_`: `ModX.Color` inside
        // `module ModX;` was refused with "unresolved type name `ModX`".
        //
        // The own-module prefix resolves the remainder against that module's
        // OWN declarations (`selfModuleTypes_` — the same set the bare
        // spelling reaches, §2.7 rule 1's "the current module's
        // declarations"), so the qualified spelling denotes the SAME entity
        // as the bare one (§2.2's "the alias is an additional qualifier, not
        // a rename"; §2.7's "a qualified name denotes the same entity as the
        // bare one").
        //
        // The arm CLAIMS the chain for the current module only when the
        // module really declares a type of that name: a prefix the module
        // does not supply leaves the spelling to the ordinary path — the same
        // diagnostic it gets today — instead of taking the chain away from a
        // shorter prefix that does match a module.
        if (t.name->parts.size() >= 2 &&
            (ctx_.hasImports() || !selfModuleName_.empty())) {
            // Build prefixes longest-first: for N parts, try N-1, N-2, ..., 1.
            for (int prefixLen = (int)t.name->parts.size() - 1;
                 prefixLen >= 1; --prefixLen) {
                std::string prefix;
                for (int k = 0; k < prefixLen; ++k) {
                    if (k > 0) prefix += '.';
                    prefix += std::string(t.name->parts[k]);
                }
                // Only honour modules that are explicitly imported in this
                // file — OR the current module's own full name (§2.7 rule 2).
                const bool ownModulePrefix =
                    (!selfModuleName_.empty() && prefix == selfModuleName_);
                if (!sourceImports_.count(prefix) && !ownModulePrefix) continue;
                const std::vector<TypeSymbol*>* exported = nullptr;
                if (ownModulePrefix)
                    exported = &selfModuleTypes_;
                else
                    exported = ctx_.importedTypesOf(prefix);
                if (!exported) continue;
                // parts[prefixLen] is the type name.
                std::string_view typeName = t.name->parts[prefixLen];
                // fix #10485 (§2.2 / §2.8.3 rule 3, v0.361): the arity the
                // reference fixes selects among the module's EXPORTED types
                // of that NAME — the qualified spelling applies the same
                // §2.2 rule the bare spelling applies, and the SAME helper
                // the expression position applies
                // (`selectExportedTypeByArity`, sema/QualifiedTypeArity.hpp).
                //
                // A.5: the type-argument list belongs to the LAST segment of
                // the qualified name, so a name with further nested segments
                // after this one fixes arity 0 for THIS type.
                const std::size_t segArity =
                    t.name->parts.size() == (std::size_t)prefixLen + 1
                        ? t.genericArgs.size()
                        : 0;
                TypeSymbol* tsymMod =
                    selectExportedTypeByArity(*exported, typeName, segArity);
                if (!tsymMod) {
                    // The CURRENT MODULE's own prefix: a type the module does
                    // not declare leaves the chain to the ordinary path (the
                    // same diagnostic the spelling gets today) — the arm
                    // claims the chain only for a type the module really
                    // declares, so a shorter prefix that does match a module
                    // keeps its claim.
                    if (ownModulePrefix) continue;
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        std::string("module `") + prefix +
                        "` has no public type `" + std::string(typeName) +
                        "` (\xC2\xA7""2.7)");
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
                // Walk remaining parts as nested types.
                for (std::size_t pi = (std::size_t)prefixLen + 1;
                     pi < t.name->parts.size(); ++pi) {
                    std::string_view part = t.name->parts[pi];
                    // per §11.6 (v0.340): no type name passes through a
                    // generic enclosing segment, module-qualified included.
                    if (reportGenericEnclosingSegment(ctx_.diagnostics(), t,
                                                      tsymMod, part)) {
                        ref.kind = TypeRef::Kind::Error;
                        return;
                    }
                    TypeSymbol* inner = nullptr;
                    for (Symbol* m : tsymMod->members) {
                        if (auto* nt = dynamic_cast<NestedTypeSymbol*>(m)) {
                            if (nt->name == part && nt->type) {
                                inner = nt->type;
                                break;
                            }
                        }
                    }
                    if (!inner) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("type `") + std::string(tsymMod->name) +
                            "` has no nested type `" + std::string(part) +
                            "` (\xC2\xA7""11.3)");
                        ref.kind = TypeRef::Kind::Error;
                        return;
                    }
                    tsymMod = inner;
                }
                // fix #10485 (§2.2 / §14.1 / Appendix C.1, v0.361): a type
                // reference supplies EXACTLY the declared number of type
                // arguments — the rule the BARE spelling applies, with the
                // SAME text, so the two spellings cannot disagree. The list
                // belongs to the LAST segment (A.5), so this is the type the
                // check is against; a TYPE position is never §22.12's
                // static-member receiver, so that branch cannot fire here.
                //
                // The reference still resolves — the bare spelling's own
                // arity error resolves the reference too — so the ref is
                // built exactly as it is on the matching path.
                checkQualifiedTypeArity(ctx_.diagnostics(), t.span, tsymMod,
                                        t.genericArgs.size(),
                                        /*asStaticMemberReceiver=*/false);
                ref.kind = TypeRef::Kind::Named;
                ref.declaration = tsymMod;
                for (const auto& ga : t.genericArgs) {
                    if (!ga) continue;
                    ref.genericArgs.push_back(resolveType(*ga, scope));
                }
                // fix #11099 follow-up (§3.6 rule 2 / §14.1 *Instantiation and
                // its site* / §36.6, v0.377): the QUALIFIED spelling is an
                // instantiation site too, so the instantiation is RECORDED
                // here — the same recording the BARE spelling makes at the end
                // of this function, through the SAME recorder.
                //
                // §3.6 rule 2, verbatim: "A use of a generic type's parameter,
                // in any member body, accessor, constructor, initializer or
                // destructor the program declares for the type, is therefore a
                // requirement of the constructed type, checked at every site
                // that names it whether or not the program reaches that
                // member". §2.2's rule ("a qualified name denotes the same
                // entity as the bare name", §2.7 rule 2) makes `Lib.S<int>`
                // and `S<int>` the SAME reference to the SAME constructed
                // type — so the requirement is checked at both spellings, or
                // at neither.
                //
                // BEFORE THIS, the qualified arm RETURNED here, so the
                // instantiation was never recorded — and EVERY per-
                // instantiation requirement that walks `instantiations_` was
                // missed at a qualified spelling: §36.6's `Task`-family
                // bare-parameter exclusion (the rule #11099 implements), the
                // §36.7 owned-field check, the §14.4 owning-element check.
                //
                // MEASURED (fix #11099 follow-up): with `class S<T> { method
                // Run(f: () -> T): T }` in the imported module `Lib`, the
                // importer's `new Lib.S<Task<int>>()` was ADMITTED with no
                // diagnostic at any severity, while the very same
                // instantiation spelled BARE (`new S<Task<int>>()`, under
                // `import Lib;`) and the very same class declared in the
                // importing module were both REFUSED with §36.6's diagnostic.
                // The member data was never the problem: the loader DOES
                // carry the imported parameter's type (the parameter's
                // `resolvedDeclType`, ModuleLoader.cpp's `convertParams`), and
                // the imported type's own type parameters (its
                // `genericParams`); the instantiation was simply not in the
                // list the requirement passes walk.
                //
                // The recording is the SAME one the bare spelling makes, so
                // the requirement passes see the same instantiation from both
                // spellings and cannot disagree about it.
                if (!t.genericArgs.empty() &&
                    t.genericArgs.size() == tsymMod->genericParams.size()) {
                    std::vector<const ast::Type*> argAsts;
                    argAsts.reserve(t.genericArgs.size());
                    for (const auto& ga : t.genericArgs)
                        if (ga) argAsts.push_back(ga.get());
                    recordGenericInstantiation(tsymMod, ref.genericArgs,
                                               argAsts, /*siteType=*/&t,
                                               /*siteKey=*/&t, t.span.begin);
                }
                // fix #11440 (§14.1 / §14.2 / §2.2 / §2.7 rule 2, v0.377):
                // the MODULE-QUALIFIED spelling is the same reference as the
                // bare one (§2.2's rule, §2.7 rule 2: "a qualified name
                // denotes the same entity as the bare one"), so the
                // instantiation site's §14.2 constraint check is asked here
                // too, through the SAME helper the bare spelling uses. No
                // second copy of a rule.
                //
                // The RECORDING of this instantiation is fix #11099's
                // follow-up (commit 465579288), which is ALREADY in this
                // tree and sits at this very place; this commit adds only
                // the §14.2 check, so the two compose: the constraint check
                // and the recording each happen once, and neither duplicates
                // the other.
                checkInstantiationSite(t, tsymMod, ref.genericArgs, scope);
                return;
            }
        }
        // §21.10 member-signature rule, v0.334: "The name may **not** appear
        // in any **member signature of an enclosing or sibling declaration** —
        // parameter, return, field/property/indexer, generic-constraint, or
        // base/interface positions of the enclosing method itself, or of any
        // member of any type declared outside the local type — which is a
        // compile error naming that rule ...; at those positions the name is
        // not in scope, but the rule is stated so the diagnostic is the named
        // one."
        //
        // The check runs BEFORE the module-children fallback below and before
        // the generic unresolved/scope diagnostics, because at a member
        // signature the name is out of scope in EVERY case — whether it was
        // already registered (the sibling-member shape, where the fallback's
        // extent test would otherwise report the §21.10 SCOPE rule) or not yet
        // (the enclosing method's own return/parameter shape, which falls all
        // the way through to "unresolved type name"). One position, one rule,
        // one message; the pre-existing diagnostics keep their own shapes at
        // every position this one does not own.
        if (inMemberSignature_ && t.name->parts.size() == 1 &&
            !inLocalTypeMembers_) {
            // The rule's sole exemption, and the reason the check is skipped
            // wholesale inside local-type members: §21.10 says "The
            // prohibition does **not** reach the local type's **own** members"
            // — `public method Twin(): Pair` inside `record Pair` is admitted.
            //
            // Skipping by `inLocalTypeMembers_` rather than by comparing the
            // resolved symbol is what the field-type sentence below requires.
            // §21.10 also says "a local type's field types may name only
            // types already in scope by that rule's list — module-visible
            // types, the enclosing class's nested types, and *earlier* local
            // types", so a local type's member naming an EARLIER local type
            // IS admitted, and the prohibition does not reach it: the rule's
            // own stated rationale is "at those positions the name is not in
            // scope", and an earlier local type is in scope there. A forward
            // reference from a local type's member to a LATER local type is a
            // different rule (§21.10's "no forward references"), which is not
            // this one and keeps its own diagnostic.
            //
            // Two sources for "this name is a local type":
            //   * the registered TypeSymbol, which exists once some body has
            //     been walked (the sibling-member shape), and
            //   * the pre-collected name set for the enclosing declaration,
            //     which covers the shapes resolved BEFORE that body — the
            //     enclosing method's own signature, and a member declared
            //     earlier than the method that declares the local type.
            // Either alone leaves a real member-signature position reported
            // under some other rule's diagnostic.
            bool isLocalName = false;
            if (ctx_.module()) {
                for (Symbol* child : ctx_.module()->children) {
                    auto* ts = dynamic_cast<TypeSymbol*>(child);
                    if (ts && ts->isLocalType && ts->name == first) {
                        isLocalName = true;
                        break;
                    }
                }
            }
            if (!isLocalName) {
                for (const std::string& n : localTypeNamesInDecl_)
                    if (n == first) { isLocalName = true; break; }
            }
            if (isLocalName) {
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    std::string("local type `") + std::string(first) +
                        "` may not appear in a member signature — a "
                        "method-local type's name is in scope only in body "
                        "positions of the declaring block, never in the "
                        "parameter, return, field, property, indexer, "
                        "generic-constraint or base/interface signature of an "
                        "enclosing or sibling declaration (§21.10)");
                ref.kind = TypeRef::Kind::Error;
                return;
            }
        }
        // fix #2198: check module children for local types (§21.10)
        if (ctx_.module() && t.name->parts.size() == 1) {
            // §21.10 "Scope and name discipline" (v0.334): "A local type's
            // name is in scope from its declaration statement to the end of
            // the innermost enclosing statement block." The registration is
            // module-lifetime so the name can be FOUND at all; this is where
            // its block-lifetime SCOPE is enforced.
            //
            // Two facts make this a search rather than a first-match:
            //   * §21.10 admits "Two different methods may each declare
            //     `record Row(…)`: the names never meet, and the types are
            //     distinct" — so several same-named local types coexist in
            //     module children, and the in-extent one must win over an
            //     out-of-extent sibling of another method.
            //   * a reference past the recorded end is OUT OF SCOPE, not
            //     unresolved, so it gets the scope rule's diagnostic rather
            //     than "unresolved type name" below — but only when no
            //     same-named local type is in scope here.
            //
            // A zero recorded end means the extent was not tracked for that
            // declaration; it counts as visible (the conservative direction —
            // it cannot falsely reject a valid program).
            TypeSymbol* outOfScopeLocal = nullptr;
            // fix #7578 (§2.2 / §2.8.3 rule 3, v0.361): §2.2's arity
            // selection among the module's OWN declarations. The module's
            // declarations are §2.7 rule 1's candidates, and the rule is "a
            // reference resolves to the first, in that rule's order, whose
            // arity its type-argument list fixes; where none has that arity,
            // it resolves to the first of them and is Appendix C.1's arity
            // error". §2.8.3 rule 3 makes the arity part of a type's
            // identity, so a module's non-generic `Box` and its generic
            // `Box<T>` are TWO types and a reference fixes one of them by
            // its type-argument list — before this fix the walk took the
            // FIRST same-named declaration whatever the reference's arity, so
            // `Box<int>` resolved to the non-generic `Box` and reported
            // Appendix C.1's arity error against it. The two now coexist —
            // the prelude's `enum DayOfWeek` (arity 0) beside a user's
            // `class DayOfWeek<T>` (arity 1), which #7578's injection fix
            // makes possible.
            //
            // The walk runs in §2.7 rule 1's ORDER: the module's own
            // declarations first, the always-available prelude names second
            // (§2.3: they "stand in those rules where an imported bare name
            // does", and an imported bare name ranks below the current
            // module's declarations). So a bare `DayOfWeek` — which fixes
            // arity 0 — passes the user's `DayOfWeek<T>` (arity 1) and
            // reaches the prelude's `enum DayOfWeek` (arity 0), while
            // `DayOfWeek<int>` reaches the user's.
            TypeSymbol* firstInScope = nullptr;
            TypeSymbol* arityMatch = nullptr;
            const std::size_t refArity7578 = t.genericArgs.size();
            for (int pass7578 = 0; pass7578 < 2; ++pass7578) {
                const bool preludePass = (pass7578 == 1);
                for (Symbol* child : ctx_.module()->children) {
                    auto* ts = dynamic_cast<TypeSymbol*>(child);
                    if (!ts || ts->name != first) continue;
                    if (ts->isSynthesizedPrelude != preludePass) continue;
                    if (ts->isLocalType && ts->localScopeEndOffset &&
                        t.span.begin.offset > ts->localScopeEndOffset) {
                        // Remember the first such and keep looking: an in-extent
                        // sibling of the same name still resolves this reference.
                        if (!outOfScopeLocal) outOfScopeLocal = ts;
                        continue;
                    }
                    if (!firstInScope) firstInScope = ts;
                    if (ts->genericArity == refArity7578) {
                        arityMatch = ts;
                        break;
                    }
                }
                if (arityMatch) break;
            }
            if (arityMatch || firstInScope) {
                TypeSymbol* ts = arityMatch ? arityMatch : firstInScope;
                ref.kind = TypeRef::Kind::Named;
                ref.declaration = ts;
                for (const auto& ga : t.genericArgs) {
                    if (!ga) continue;
                    ref.genericArgs.push_back(resolveType(*ga, scope));
                }
                return;
            }
            if (outOfScopeLocal) {
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    std::string("local type `") + std::string(first) +
                        "` is not in scope here — a local type's name is in "
                        "scope only from its declaration statement to the end "
                        "of the innermost enclosing statement block (§21.10)");
                ref.kind = TypeRef::Kind::Error;
                return;
            }
        }
        // fix #7085 (§2.7 chain-head row, v0.343): the enclosing type's
        // member is the LAST rule-1 candidate at a chain head, so it is the
        // answer only when no EARLIER position answered the name. Every
        // earlier position is consulted above — the module's declarations
        // (#6425's local-type head and the module-children fallback), the
        // import ALIASES (§2.2), the imported bare names (the §2.2
        // collision arm), and the always-available names (Slice S24) — and
        // each of them returned or set `sym` when it applied. Nothing did,
        // so the deferred member is bound here rather than the name being
        // reported unresolved.
        if (chainHeadHasEnclosingMember && chainHeadEnclosingMember) {
            sym = chainHeadEnclosingMember;
        } else {
            {
                std::string msg = std::string("unresolved type name `") +
                                  std::string(first) + "`";
                std::string hint = owningRenameHint(first);  // v0.168 (#1372)
                if (!hint.empty()) msg += "; " + hint;
                ctx_.diagnostics().report(Severity::Error, t.span.begin, msg);
            }
            ref.kind = TypeRef::Kind::Error;
            return;
        }
        }  // end of the `if (!sym)` that the #6425 local-type head can leave
    }
    // fix #7085 (§2.7 warning row, v0.343): "chain head resolves to a type
    // while a same-named accessible member exists — warn, *unless* the
    // member's declared type is the resolved type (or an instantiation of the
    // resolved generic)".
    //
    // The chain head resolved to a type that is NOT the enclosing type's
    // same-named member (the member is the deferred one, above), so that
    // member is shadowed at this chain head and the spec asks for the
    // warning. The carve-out — the member's declared type IS the resolved
    // type — is decided inside the helper, and it holds exactly for the
    // nested-type member whose type IS the resolved type (nothing is
    // shadowed then).
    if (chainHeadHasEnclosingMember && chainHeadEnclosingMember &&
        chainHeadEnclosingMember != sym) {
        const TypeSymbol* resolvedType = nullptr;
        if (const auto* ts = dynamic_cast<const TypeSymbol*>(sym))
            resolvedType = ts;
        else if (const auto* nts = dynamic_cast<const NestedTypeSymbol*>(sym))
            resolvedType = nts->type;
        if (resolvedType)
            warnChainHeadMemberShadowedByType(
                ctx_, first, resolvedType, chainHeadEnclosingMember,
                t.span.begin, ChainHeadWarningPosition::Type);
    }
    // For multi-part QualifiedNames, descend through the looked-up symbol's
    // nested types for each subsequent part. Per Grammar A.8 / §11.3:
    // `Outer.Inner` means Inner is a nested type declared inside Outer.
    // The final resolved TypeSymbol is the one for the last part.
    //
    // If the first part resolves to a non-TypeSymbol (e.g. a TypeAliasSymbol
    // or a module-level alias), fall back to treating the whole name as a
    // single opaque reference with no declaration — the same as the pre-fix
    // `Module.Name`-style handling for any non-TypeSymbol first part.
    //
    // §11.3 / #482 fix C: a single-part name may resolve via lookupName to a
    // NestedTypeSymbol* (now that fix C stores the real pointer instead of
    // nullptr). NestedTypeSymbol does NOT inherit TypeSymbol, so the
    // dynamic_cast below would give null and we'd set declaration=nullptr.
    // Handle it before the cast: a single-part nested-type reference inside
    // the outer class body is exactly `Inner` — follow NestedTypeSymbol::type
    // as the resolved TypeSymbol. (A multi-part form `Outer.Inner` reaches
    // here via the qualified-name walk in the `else` branch with `sym` = the
    // outer TypeSymbol — that path is unchanged.)
    auto* tsym = dynamic_cast<TypeSymbol*>(sym);
    // stdlib §4.20 (#8472): set by the #5172 arity redirect for `Counter<K>`.
    bool counterRedirect = false;
    if (!tsym) {
        // §11.3 / #482 fix C: check for NestedTypeSymbol (inner enum/class
        // referenced by a single unqualified name inside the outer class body).
        if (auto* nts = dynamic_cast<NestedTypeSymbol*>(sym)) {
            if (nts->type) {
                tsym = nts->type;
                // Fall through into the else branch (tsym now non-null) to
                // handle any remaining qualified parts and set declaration.
                // For a single-part name there are no further parts, so the
                // loop below is a no-op and declaration = tsym is set.
            }
        }
    }
    if (!tsym) {
        // §27.8: type aliases are pure synonyms. If the symbol is a
        // TypeAliasSymbol, resolve the alias transparently by copying the
        // underlying type's resolved TypeRef into `ref`. This makes alias-typed
        // locals behave identically to the underlying type for operator dispatch,
        // lambda-target inference, and all other typecheck paths (fix #578).
        if (auto* aliasSym = dynamic_cast<TypeAliasSymbol*>(sym)) {
            const auto* aliasDecl =
                dynamic_cast<const ast::TypeAlias*>(aliasSym->decl);
            if (aliasDecl && aliasDecl->aliasedType) {
                // fix #4764 (§27.8, v0.307): "A generic alias may not
                // reference itself (no recursive aliases)" — and the same
                // rule holds for a non-generic alias and for an indirect
                // (mutual) cycle: nothing downstream can give a self- or
                // mutually-referential alias body "a concrete type after
                // substitution" (§27.8). Detect the cycle BEFORE recursing
                // into `aliasedType` below: push `aliasDecl` on the on-stack
                // guard (RAII-popped on every exit from this block,
                // including the early returns), and if it is already on the
                // stack, this reference reaches back to an alias currently
                // being expanded further up this same call — a cycle direct
                // (`Loop<T> := Loop<T>`) or indirect (`A := B; B := A`).
                // Report once, at the innermost re-entry, and resolve to
                // Error rather than recursing further (previously: unbounded
                // recursion / SIGSEGV, issue #4764).
                //
                // fix #4784 (§27.8, v0.307): a re-entrant push at THIS SAME
                // source location can be reached more than once — a built-in
                // generic head's Named/no-declaration TypeRef looks
                // (to `resolveAliasForwardReferences`, fix #4047) exactly
                // like an unresolved forward alias reference, so it re-walks
                // an already-rejected cyclic body a second time
                // (`Loop2 := Array<Loop2>`); a compound alias body with more
                // than one self-referencing occurrence (a function type's
                // param AND return slot, `Fn3 := (Fn3) -> Fn3`) re-walks the
                // WHOLE body from each occurrence's own expansion, so each
                // occurrence is reported once from the other's walk and once
                // from its own. `reportedRecursiveAliasSites_` is keyed on
                // (aliasDecl, exact source location), so a second report at a
                // location already reported for this alias is suppressed —
                // a genuinely DIFFERENT occurrence (different location) is
                // never suppressed, only a re-visit of one already reported.
                if (!aliasResolutionStack_.insert(aliasDecl).second) {
                    if (reportedRecursiveAliasSites_
                            .insert({aliasDecl,
                                     {t.span.begin.line, t.span.begin.column}})
                            .second) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("type alias `") +
                                std::string(aliasDecl->name) +
                                "` is recursive (\xC2\xA7""27.8) \xE2\x80\x94 a "
                                "type alias may not reference itself, directly "
                                "or through a chain of other aliases");
                    }
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
                struct AliasStackGuard {
                    std::unordered_set<const ast::TypeAlias*>& stack;
                    const ast::TypeAlias* decl;
                    ~AliasStackGuard() { stack.erase(decl); }
                } aliasStackGuard{aliasResolutionStack_, aliasDecl};
                // fix #6329 (§27.8, v0.338): the on-stack guard above tracks
                // aliases whose BODY is being expanded. This reference site's
                // own type arguments are NOT part of that expansion — they
                // are a sibling subtree — so `Id<Id<int>>` at a use site
                // re-entered the guarded arm for the inner `Id<int>` while
                // the OUTER `Id` was still on the stack and was rejected as
                // "type alias `Id` is recursive". §27.8 bans self-reference
                // "in its aliased type or in its `where` clause": it
                // constrains the DECLARATION, and `Id<Id<int>>` names `Id`
                // only in an argument position, expanding to `int`, with no
                // cycle. This guard pops the alias for the duration of
                // argument resolution and restores it on exit.
                //
                // Soundness: a cycle is only reachable through an alias
                // BODY. Popping for a finite argument subtree cannot hide
                // one — every alias reached inside that subtree is pushed
                // again on entry, so a cycle closing back on this alias is
                // caught at the NEXT push, and the argument subtree itself
                // is finite, so resolution still terminates.
                //
                // Deliberately NOT applied to the `where`-clause constraint
                // validation below: `type Sorted<T> := Array<T> where T:
                // Sorted<T>;` is a compile error §27.8 states explicitly
                // ("or in its `where` clause"), and
                // `recursive_type_alias_diag_4784.where_clause_self_bound_
                // current_wording_pinned` pins that rejection. Popping there
                // would silently ACCEPT a shape the spec bans.
                struct AliasArgsGuard {
                    std::unordered_set<const ast::TypeAlias*>& stack;
                    const ast::TypeAlias* decl;
                    bool popped;
                    AliasArgsGuard(std::unordered_set<const ast::TypeAlias*>& s,
                                   const ast::TypeAlias* d)
                        : stack(s), decl(d), popped(s.erase(d) != 0) {}
                    ~AliasArgsGuard() {
                        if (popped) stack.insert(decl);
                    }
                };
                // fix #4167 (§27.8, v0.298): a reference to a GENERIC alias
                // that does not supply exactly the alias's own declared
                // number of type arguments has no sound resolution — this
                // branch below copies the alias's CACHED underlying TypeRef
                // (resolved once, at the alias's own declaration site, with
                // the alias's generic params bound as `nullptr` markers in a
                // throwaway scope) verbatim into every reference site; it
                // never substitutes `t.genericArgs` into that cached ref, so
                // an omitted or miscounted argument list is silently
                // ignored rather than caught. For an alias whose body IS (or
                // reduces to) one of its own type parameters —
                // `type IdP11<T> := T;` — a bare reference's cached
                // underlying TypeRef is `Kind::Named` with
                // `declaration == nullptr`: exactly the shape §26.2 reserves
                // for "the target is a type parameter", and nothing
                // downstream can tell it apart from the legitimate
                // declaration-less shape locally-resolved builtins use
                // (`Array<T>`, `IEnumerable<T>`, …) — `extension IdP11`
                // (bare) reached codegen with a permanently dead, uncallable
                // member block and zero diagnostics (issue #4167). This
                // check closes the hole at its root, for every reference
                // context a bare/miscounted generic-alias name can appear in
                // (locals, fields, parameters, extension targets, …), not
                // just extension targets — completing, for aliases, the
                // same generic-arity check the ordinary-TypeSymbol arm gives
                // a few lines below (search this file for "Generic-arity
                // check"). NOTE (narrow #4167, review-caught): no normative
                // spec section states this reference-site arity rule for
                // EITHER arm — searched §11.3 "Member body" (member-clash
                // rules, unrelated), Appendix C.4 "Generics" (entirely
                // `where`-clause constraint/substitution semantics, no
                // argument-count rule), §14.1-§14.6 (§14.5 states the
                // omit-or-supply-in-full rule for a generic METHOD CALL's
                // type-argument list, a different subject), and Appendix
                // C.1 "Type system" (no matching bullet); filed as issue
                // #4181 — a genuine spec gap, not a citation this comment
                // can correctly make. Unlike the ordinary-TypeSymbol arm, a
                // wholly bare (zero-argument) reference is
                // ALSO rejected here when the alias is generic: the
                // TypeSymbol check tolerates an omitted argument list (a
                // "raw" reference to the real declared type, which still
                // carries a genuine declaration downstream); a generic
                // alias has no such safe fallback; its cached underlying
                // ref is the ONLY representation available and — as above —
                // is indistinguishable from a bare type-parameter reference
                // when the alias's body is one.
                if (t.genericArgs.size() != aliasDecl->genericParams.size()) {
                    ctx_.diagnostics().report(
                        Severity::Error, t.span.begin,
                        "generic-argument count does not match type "
                        "alias `" + std::string(aliasDecl->name) +
                        "`'s generic-parameter count (\xC2\xA7""27.8)");
                    // Resolve any supplied args anyway so the AST is fully
                    // visited (matches the primitive-generic-args error
                    // path above).
                    for (const auto& ga : t.genericArgs) {
                        if (ga) resolveType(*ga, scope);
                    }
                    ref.kind = TypeRef::Kind::Error;
                    return;
                }
                // fix #4105 (aliasScope fallback, narrower): when resolving a
                // generic alias's aliasedType (e.g. `type Alias<T> := [1]T;`)
                // at a reference site whose scope does NOT bind `T` (e.g. a
                // method return type), the inner `T` must still resolve.  Build
                // a per-alias scope binding the alias's own generic params and
                // pass it to resolveType.  This is the broad-coverage fallback
                // for nested non-bare alias bodies.
                //
                // fix #8213 (§27.8, v0.355): the alias body is resolved in the
                // alias's DECLARATION scope, NOT in the reference site's scope.
                // §27.8: "A type alias is a pure synonym — it does not create a
                // new type." The alias denotes the ONE type its declaration
                // denotes, and the names its body may name are the ones visible
                // at that declaration — the module scope plus the alias's own
                // generic parameters. The old parent (`scope`, the REFERENCE
                // site's scope) let a type parameter spelled like a builtin
                // CAPTURE the body: `type GMap := Dictionary<Guid, int>;`
                // used inside `F<Guid>` denoted `Dictionary<F's Guid, int>`
                // instead of `Dictionary<System.Guid, int>`, so r4c ACCEPTED a
                // `Dictionary<int, int>` where a `Dictionary<Guid, int>` was
                // required, r4e REJECTED a real `Dictionary<Guid, int>`, and
                // r4b ACCEPTED an `int` index on a Guid-keyed dictionary.
                //
                // The parent is the module scope — the SAME scope object
                // resolveTopDecl's TypeAlias arm and
                // resolveAliasForwardReferences use as the alias body's
                // declaration scope, so a body now resolves IDENTICALLY at its
                // declaration and at every reference site. #4105's fallback is
                // preserved: the alias's OWN generic parameters are bound as
                // markers in `aliasScope` itself, so `type Alias<T> := [1]T;`
                // still resolves its `T` from a reference site that does not
                // bind `T`.
                Scope aliasScope;
                aliasScope.parent = moduleScope_ ? moduleScope_ : scope;
                for (const auto& g : aliasDecl->genericParams) {
                    aliasScope.names[g.name] = nullptr;
                }
                // fix #4447 (§27.8, v0.300): when the alias body is EXACTLY a
                // bare generic param (`type IdP11<T> := T;`), the bare `T`
                // must resolve to the CONCRETE type arg (`int`), not an
                // "unresolved type name" error.  Build the alias-substitution
                // map first; if the aliased type is a bare generic param
                // (single-part Named with no generic args and no declaration),
                // look it up in aliasSubst and use the concrete type directly.
                std::unordered_map<std::string_view, TypeRef*> aliasSubst;
                {   // fix #6329: pop the alias off the cycle guard while
                    // resolving THIS reference site's own arguments.
                    AliasArgsGuard aliasArgsGuard{aliasResolutionStack_,
                                                  aliasDecl};
                    for (std::size_t gi = 0;
                         gi < aliasDecl->genericParams.size() &&
                         gi < t.genericArgs.size(); ++gi) {
                        if (!t.genericArgs[gi]) continue;
                        TypeRef* concreteArg =
                            resolveType(*t.genericArgs[gi], scope);
                        if (!concreteArg) continue;
                        aliasSubst[aliasDecl->genericParams[gi].name] =
                            concreteArg;
                    }
                }
                TypeRef* underlying = nullptr;
// Two guards on this fast path, both exclusions of the same
                // shape (a body that is NOT "EXACTLY a bare generic param").
                //
                // fix #6324 (§27.8, v0.338): a nullable alias body (`type Nl<T>
                // := T?`) is NOT the "body is EXACTLY a bare generic param"
                // shape this fast path was written for. The `?` is carried on
                // `ast::Type::nullable`, not inside `name->parts`, so a `T?`
                // body satisfies every condition below and the fast path used
                // to hand the concrete argument back verbatim — dropping the
                // `?` on the floor, because the substitution that preserves it
                // (SubstArgs.cpp's `applyBareParamSubst`, `T? -> int?`) is
                // exactly what returning early skips. The result was a
                // REJECT-to-ACCEPT-grade divergence from the §27.8 synonym
                // rule: `Nl<int>` resolved as bare `int`, so `var m: Nl<int>
                // := null;` was rejected "the initializer for `m` is nullable
                // but the target type is non-nullable (§7)" while the
                // control `var m: int? := null;` compiles. Fall through to the
                // general resolve + substituteAliasGenericArgs path for a
                // nullable body, which re-reads the `?` off the alias body and
                // applies it to the concrete type — §27.8: "Each instantiation
                // of the alias is interchangeable with the corresponding
                // instantiation of the aliased type", so `Nl<int>` IS `int?`.
                //
                // fix #6340 (§2.2, §2.7 rule 2, §27.8, v0.338): a body reached
                // by a QUALIFIED spelling names its target regardless of a
                // same-named parameter. `type W<Exception> := System.Exception;`
                // declares a parameter named `Exception` that the body does
                // NOT mention -- §2.2 states the always-available built-in "is
                // reached by ... its module's qualified name (`System.Exception`)"
                // and §2.7 rule 2 reaches a dotted name by matching its prefix
                // against a module, which a bare type parameter cannot be. So
                // `W<int>` is `System.Exception`, not `int`. #4698 stamps
                // `aliasQualifiedBuiltin` when it strips such a qualifier, and
                // the bare-parameter lookup below is by NAME alone -- it cannot
                // tell this from `type Id<T> := T`. Excluding the stamped shape
                // sends the body down the general resolveNamed path, which
                // resolves the qualifier correctly. This is #4698's own
                // exclusion, the one `paramHead` (SubstArgs.cpp) already
                // applies on the substitution path.
                if (aliasDecl->aliasedType &&
                    !aliasDecl->aliasedType->nullable &&
                    aliasDecl->aliasedType->kind == ast::TypeKind::Named &&
                    aliasDecl->aliasedType->name &&
                    !aliasDecl->aliasedType->aliasQualifiedBuiltin &&
                    aliasDecl->aliasedType->name->parts.size() == 1 &&
                    aliasDecl->aliasedType->genericArgs.empty()) {
                    auto it = aliasSubst.find(
                        aliasDecl->aliasedType->name->parts.front());
                    if (it != aliasSubst.end()) {
                        underlying = it->second;
                    }
                }
                if (!underlying) {
                    if (TypeRef* resolved =
                            resolveType(*aliasDecl->aliasedType, &aliasScope)) {
                        underlying = resolved;
                    } else {
                        // fix #8213 (§27.8, v0.355): the fallback resolves the
                        // body in the DECLARATION scope too — resolving it in
                        // the reference site's scope here would reintroduce the
                        // capture the `aliasScope` parent above just removed.
                        underlying = resolveType(
                            *aliasDecl->aliasedType,
                            moduleScope_ ? moduleScope_ : scope);
                    }
                }
                if (underlying) {
                    // fix #4188 (§27.8, v0.298): `underlying` is the alias's
                    // CACHED TypeRef, resolved once at the alias's own
                    // declaration against a throwaway scope that binds the
                    // alias's own parameters to nullptr markers
                    // (resolveTopDecl's TypeAlias arm) — so it still carries
                    // those parameters UNBOUND. Without substituting THIS
                    // reference site's concrete arguments in, a generic
                    // alias used as e.g. a call argument's local type
                    // resolved to `declaration = Box` (correct, #1462) but
                    // `genericArgs = [T-unbound]` instead of `[int]` — the
                    // spec's own "each instantiation of the alias is
                    // interchangeable with the corresponding instantiation
                    // of the aliased type" (§27.8) requires the latter.
                    // Downstream, a bare/unbound `T` here is indistinguishable
                    // from "cannot infer this generic method type parameter
                    // from this argument", so a call passing such a value
                    // silently fell back to the UNSPECIALIZED generic-method
                    // template — an IR-verifier failure (call parameter type
                    // vs. the concrete argument's specialized struct type).
                    std::unordered_map<std::string_view, TypeRef*> aliasSubst;
                    {   // fix #6329: same argument guard as the first
                        // substitution map above — this second map re-
                        // resolves the same reference site's arguments, so
                        // it needs the same pop.
                        AliasArgsGuard aliasArgsGuard{aliasResolutionStack_,
                                                      aliasDecl};
                        for (std::size_t gi = 0;
                             gi < aliasDecl->genericParams.size() &&
                             gi < t.genericArgs.size(); ++gi) {
                            if (!t.genericArgs[gi]) continue;
                            TypeRef* concreteArg =
                                resolveType(*t.genericArgs[gi], scope);
                            if (!concreteArg) continue;
                            aliasSubst[aliasDecl->genericParams[gi].name] =
                                concreteArg;
                        }
                    }
                    underlying =
                        substituteAliasGenericArgs(underlying, aliasSubst,
                                                    t.span.begin);
                    // fix #4464 (§14.2, §27.8, v0.298): a generic type alias
                    // may carry `where` clauses (§27.8: "uses of the alias must
                    // satisfy it"). The substitution above substituted the
                    // concrete args into the alias body, but the alias's own
                    // `where` clauses were never checked against those concrete
                    // args. Walk each GenericParamSymbol's constraints (populated
                    // by SymbolCollection::collectGenericParams from
                    // aliasDecl->genericConstraints) and validate the concrete
                    // substitution against each bound.
                    for (std::size_t gi = 0; gi < aliasSym->genericParams.size();
                         ++gi) {
                        auto* gp =
                            dynamic_cast<GenericParamSymbol*>(aliasSym->genericParams[gi]);
                        if (!gp || gp->constraints.empty()) continue;
                        auto it = aliasSubst.find(gp->name);
                        if (it == aliasSubst.end()) continue;
                        TypeRef* arg = it->second;
                        if (!arg) continue;
                        // Build a scope for resolving constraint bounds: module
                        // names plus the alias's own generic-param markers.
                        Scope boundModule;
                        if (ctx_.module()) {
                            for (Symbol* child : ctx_.module()->children) {
                                if (!child->name.empty())
                                    boundModule.names[child->name] = child;
                            }
                        }
                        Scope boundScope;
                        boundScope.parent = &boundModule;
                        for (const auto& g : aliasDecl->genericParams) {
                            boundScope.names[g.name] = nullptr;
                        }
                        for (const auto& c : gp->constraints) {
                            // Spellings for TypeRef* args (no ast::Type needed).
                            auto typeRefSpelling =
                                [](const TypeRef* r) -> std::string {
                                if (!r) return "<type>";
                                if (r->kind == TypeRef::Kind::Named) {
                                    if (r->declaration)
                                        return std::string(r->declaration->name);
                                    if (!r->importedName.empty())
                                        return std::string(r->importedName);
                                } else if (r->kind == TypeRef::Kind::Primitive) {
                                    // Mirror the names in primitiveFromName (TypeResolution.cpp).
                                    switch (r->primitive) {
                                        case PrimitiveType::Bool:    return "bool";
                                        case PrimitiveType::Char:    return "char";
                                        case PrimitiveType::String:   return "string";
                                        case PrimitiveType::Int:      return "int";
                                        case PrimitiveType::UInt:     return "uint";
                                        case PrimitiveType::Long:     return "long";
                                        case PrimitiveType::ULong:    return "ulong";
                                        case PrimitiveType::Byte:     return "byte";
                                        case PrimitiveType::SByte:   return "sbyte";
                                        case PrimitiveType::Short:   return "short";
                                        case PrimitiveType::UShort:  return "ushort";
                                        case PrimitiveType::Float:   return "float";
                                        case PrimitiveType::Double:   return "double";
                                        case PrimitiveType::Decimal:  return "decimal";
                                        case PrimitiveType::Object:   return "Object";
                                        default: break;
                                    }
                                }
                                return "<type>";
                            };
                            // fix #10614 (§14.2, v0.361): name it WHOLE.
                            std::string argName = typeArgSpelling(arg);

                            // "type" bound: satisfied when arg conforms to the bound
                            // type (BFS over arg's base types).
                            if (c.kind == "type") {
                                TypeRef* bound = nullptr;
                                if (c.astBound) {
                                    bound = resolveType(*c.astBound, &boundScope);
                                } else if (c.importedBound) {
                                    bound = c.importedBound;
                                }
                                if (!bound) continue;
                                // fix-forward #5086 (§14.2, v0.307): pass
                                // ctx_ so the nested-generic substitution
                                // branch does not dereference a null
                                // SemaContext*.
                                //
                                // fix-forward #10112 (§14.2 *Type-parameter
                                // bounds*, v0.361): an OPEN bound — one whose
                                // arguments still name an enclosing type
                                // parameter — may only be satisfied at the
                                // FIRST instantiation of the bound's
                                // declaration in the candidate's conformance
                                // chain (see `sema/OpenTypeBound.hpp`).
                                bool satisfied =
                                    ::bezel::sema::argSatisfiesTypeBound(
                                        arg, bound, &ctx_,
                                        ::bezel::sema::typeBoundIsOpen(
                                            bound),
                                        // fix #10980 (§14.2 *Type-parameter
                                        // bounds*, v0.376): the alias's OWN
                                        // type parameter — the constraint's
                                        // parameter — is the CANDIDATE at
                                        // every depth of the bound
                                        // (`where T: IA<Bo<T>>`), so the
                                        // walk substitutes it there.
                                        gp->name);
                                // A "type" bound that is itself a type parameter:
                                // resolve it through aliasSubst to get the concrete
                                // bound before emitting the diagnostic.
                                if (!satisfied &&
                                    bound->kind == TypeRef::Kind::Named &&
                                    !bound->declaration && bound->astNode &&
                                    bound->astNode->name &&
                                    bound->astNode->name->parts.size() == 1) {
                                    std::string_view bpName =
                                        bound->astNode->name->parts.front();
                                    auto jt = aliasSubst.find(bpName);
                                    if (jt != aliasSubst.end() && jt->second &&
                                        jt->second->declaration) {
                                        bound = jt->second;
                                        // fix-forward #5086 (§14.2, v0.307):
                                        // same ctx_ requirement as above.
                                        satisfied =
                                            ::bezel::sema::argSatisfiesTypeBound(
                                                arg, bound, &ctx_,
                                                ::bezel::sema::typeBoundIsOpen(
                                                    bound));
                                    }
                                }
                                if (!satisfied) {
                                    // fix #10597 (§14.2 *Constraints* /
                                    // §14.1 *Instantiation and its site*,
                                    // v0.361): the bound as the constraint
                                    // DECLARES it — the head AND its type
                                    // arguments.
                                    //
                                    // `IBox<string>` IS an instantiation
                                    // (§14.1: "An instantiation of a generic
                                    // declaration is the constructed type or
                                    // constructed member obtained by
                                    // substituting type arguments for its
                                    // type parameters"), so §14.2's
                                    // diagnostic names it WHOLE: the head
                                    // alone (`IBox`) admits a DIFFERENT set
                                    // of substitutions, so the reader cannot
                                    // tell WHICH constraint was violated.
                                    //
                                    // The DECLARED branch used to spell the
                                    // HEAD ONLY, while the IMPORTED branch
                                    // of the same block appended the type
                                    // arguments — the two branches of ONE
                                    // spelling disagreed, and this path was
                                    // a THIRD, independent copy of the
                                    // defect #10454 reports for the call
                                    // and declaration sites.
                                    //
                                    // The tree's ONE speller
                                    // (spellTypeRefWithArgs,
                                    // src/sema/TypeSpelling.hpp) is what the
                                    // other §14.2 sites read, so the same
                                    // bound is spelled the same way
                                    // everywhere.
                                    std::string boundName;
                                    if (bound->kind == TypeRef::Kind::Named) {
                                        if (bound->declaration) {
                                            boundName =
                                                spellTypeRefWithArgs(bound);
                                        } else if (!bound->importedName.empty()) {
                                            // The IMPORTED head keeps its
                                            // IMPORTED spelling —
                                            // `spellTypeRefWithArgs` spells a
                                            // declaration-less bound by
                                            // `headName()`, which is not the
                                            // imported spelling.
                                            boundName = bound->importedName;
                                            if (!bound->genericArgs.empty()) {
                                                std::string withArgs = boundName + "<";
                                                for (std::size_t i = 0;
                                                     i < bound->genericArgs.size();
                                                     ++i) {
                                                    if (i > 0) withArgs += ", ";
                                                    withArgs +=
                                                        typeRefSpelling(
                                                            bound->genericArgs[i]);
                                                }
                                                withArgs += '>';
                                                boundName = std::move(withArgs);
                                            }
                                        }
                                    }
                                    if (boundName.empty()) boundName = "<type>";
                                    ctx_.diagnostics().report(
                                        Severity::Error, t.span.begin,
                                        std::string("type argument `") +
                                            argName +
                                            "` does not satisfy the "
                                            "constraint `where " +
                                            std::string(gp->name) + ": " +
                                            boundName + "` (§14.2)");
                                }
                                continue;
                            }
                            // All other constraint kinds ("class", "value", "notnull",
                            // "new", …): checked inline using the same logic as
                            // checkOneConstraint.
                            bool violated = false;
                            std::string reason;
                            if (c.kind == "notnull") {
                                violated = arg->nullable;
                                reason = "notnull";
                            } else if (c.kind == "class") {
                                // §14.2: non-nullable reference types only.
                                if (arg->nullable) {
                                    violated = true;
                                } else {
                                    TypeCategory cat = categorize(arg);
                                    violated = (cat == TypeCategory::Value);
                                }
                                reason = "class";
                            } else if (c.kind == "value") {
                                // §14.2: non-nullable value types only.
                                if (arg->nullable) {
                                    violated = true;
                                } else {
                                    TypeCategory cat = categorize(arg);
                                    violated = (cat == TypeCategory::Reference);
                                }
                                reason = "value";
                            } else if (c.kind == "new") {
                                bool decided = false;
                                bool ok = typeSatisfiesNewConstraint(
                                    arg, ctx_, decided);
                                violated = (decided && !ok);
                                reason = "new()";
                            }
                            // "sendable" and "hashable" are deferred (require
                            // late resolution, same as checkOneConstraint).
                            if (violated) {
                                ctx_.diagnostics().report(
                                    Severity::Error, t.span.begin,
                                    std::string("type argument `") + argName +
                                        "` does not satisfy the constraint `where " +
                                        std::string(gp->name) + ": " + reason +
                                        "` (§14.2)");
                            }
                        }
                    }
                    // Copy the underlying kind and payload into ref. The nullable
                    // flag on ref was already set from the syntactic `?` suffix in
                    // resolveType; the underlying type's nullable flag is
                    // independent (a bare alias mention `Meters` is not nullable
                    // even if the aliased type happened to be `double?`).
                    bool savedNullable = ref.nullable;
                    const ast::Type* savedAstNode = ref.astNode;
                    ref = *underlying;
                    // Restore the original astNode and nullable so diagnostics and
                    // null-safety checks still refer to the use site, not the
                    // alias declaration. If the use site wrote `Pred?`, honour it.
                    ref.astNode = savedAstNode;
                    ref.nullable = savedNullable || underlying->nullable;
                    // §32.12 clause 1 (v0.370): the alias's USE SITE is an
                    // instantiation site of the aliased type — §27.8: "each
                    // instantiation of the alias is interchangeable with the
                    // corresponding instantiation of the aliased type". A
                    // `Ptr<T>` reached through an alias is therefore a
                    // `Ptr<T>` spelling, and the §32.12 pointee gate applies
                    // to it exactly as it applies to the direct spelling.
                    //
                    // The site is RECORDED here and DECIDED in the one
                    // deferred pass (`checkPtrPointeeSites`), like every
                    // other `Ptr<T>` site — one place decides.
                    //
                    // The ALIAS's own declaration site was recorded when the
                    // alias BODY was resolved (through `resolveNamed`'s `Ptr`
                    // arm), and there the pointee still names the alias's
                    // own parameter — §3.6 rule 2 leaves that undecided, and
                    // the USE SITE below is where the binding becomes
                    // concrete.
                    const TypeSymbol* ptrBuiltin = ctx_.builtinClassSym("Ptr");
                    if (ptrBuiltin && ref.kind == TypeRef::Kind::Named &&
                        ref.declaration == ptrBuiltin &&
                        ref.genericArgs.size() == 1)
                        recordPtrPointeeSite(t, ref.genericArgs[0]);
                    // #1462 / §27.8: restoring astNode to the use site hides the
                    // underlying type's syntactic name-head from every check that
                    // identifies a builtin collection/wrapper by head. Carry the
                    // underlying head on the TypeRef itself so those checks (sema,
                    // ownership, codegen — static or not) see through the alias.
                    // `ref = *underlying` already copied underlying's own
                    // aliasResolvedHead (non-empty for a CHAINED alias
                    // `type A := B := OwningArray`); if it is empty (underlying is a
                    // concrete type), take underlying's syntactic head, then its
                    // importedName.
                    if (ref.aliasResolvedHead.empty()) {
                        if (underlying->astNode && underlying->astNode->name &&
                            !underlying->astNode->name->parts.empty())
                            ref.aliasResolvedHead =
                                underlying->headName();
                        else
                            ref.aliasResolvedHead = underlying->importedName;
                    }
                    // fix #4105 (§27.8, v0.300): update the cache for the
                    // alias's aliasedType AST node so that subsequent
                    // ctx_.resolvedType(aliasDecl->aliasedType) calls return the
                    // fully-resolved underlying type without re-invoking
                    // resolveNamed.  The alias node itself (aliasDecl) is NOT the
                    // cache key — only its aliasedType is (the Type node that
                    // resolveTopDecl and resolveType stored in the cache on the
                    // first forward pass).  Also update the cache for the Type
                    // node `t` that was passed to this resolveNamed call — when
                    // resolveNamed is called with a Type annotation node (e.g.
                    // the "A" in "var x: A"), `t` points to that Type node and
                    // its cache entry was set in the first forward pass as
                    // Kind::Named, TypeAliasSymbol.  This entry is also never
                    // refreshed by the alias-transparency arm, so every consumer
                    // that reads ctx_.resolvedType(t) (including binding-pattern
                    // type annotation resolution) gets the stale entry.
                    // Updating both entries ensures the Type node's cache is
                    // refreshed whenever the alias chain is followed.
                    ctx_.setResolvedType(
                        static_cast<const ast::Type*>(
                            aliasDecl->aliasedType.get()),
                        &ref);
                    ctx_.setResolvedType(&t, &ref);
                    return;
                }
            }
        }
        // Unknown symbol kind (or alias with unresolved underlying type) — treat
        // as a Named pointing to no declaration, matching the prior behaviour.
        ref.kind = TypeRef::Kind::Named;
        ref.declaration = nullptr;
    } else {
        // per §11.3 / Grammar A.8: follow each remaining part of the
        // qualified name as a nested-type lookup within the current TypeSymbol.
        for (std::size_t pi = 1; pi < t.name->parts.size(); ++pi) {
            std::string_view part = t.name->parts[pi];
            // per §11.6 (v0.340): no type name passes through a generic
            // enclosing segment — Appendix C.1's arity error. (§2.2's arity
            // selection of a same-named NON-generic head is applied at the
            // HEAD lookup above — fix #7013: a chain head fixes arity 0, so
            // a generic head loses to an imported non-generic type of the
            // same name, and this error is what stands when there is none.)
            if (reportGenericEnclosingSegment(ctx_.diagnostics(), t, tsym,
                                              part)) {
                ref.kind = TypeRef::Kind::Error;
                return;
            }
            TypeSymbol* inner = nullptr;
            for (Symbol* m : tsym->members) {
                if (auto* nt = dynamic_cast<NestedTypeSymbol*>(m)) {
                    if (nt->name == part && nt->type) {
                        inner = nt->type;
                        break;
                    }
                }
            }
            if (!inner) {
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    std::string("type `") + std::string(tsym->name) +
                    "` has no nested type named `" + std::string(part) +
                    "` (§11.3)");
                ref.kind = TypeRef::Kind::Error;
                return;
            }
            tsym = inner;
        }
        ref.kind = TypeRef::Kind::Named;
        ref.declaration = tsym;
        // Generic-arity check (§14.1 / §2.8.3 / Appendix C.1): every type reference
        // supplies exactly the declared number of type arguments.  A bare reference
        // to a generic type (arity 0) must be rejected just as a wrong-arity
        // reference is; the first conjunct (`!t.genericArgs.empty()`) suppressed
        // precisely the bare-reference case that §14.1 makes an error.
        if (t.genericArgs.size() != tsym->genericParams.size()) {
            // fix #5172 (§2.2, v0.310): if the type's bare name has a
            // matching builtin arity in `builtinTypeArity` (a §2.3
            // always-available candidate the local non-generic declaration
            // shadowed in the bare-name scope), the spec's arity-selects
            // rule means the arity error is misleading — the user's
            // arity actually matches the §2.3 builtin. Redirect to
            // Slice S24 (which knows the always-available builtin set) by
            // re-resolving with an empty scope, so it can emit the
            // proper "does not match built-in type" diagnostic (or, for
            // a name that IS a builtin at the same arity, none at all).
            int builtinAr = (t.name && t.name->parts.size() == 1)
                                ? builtinTypeArity(t.name->parts.front())
                                : kNotBuiltin;
            if (builtinAr != kNotBuiltin &&
                builtinAr == static_cast<int>(t.genericArgs.size())) {
                // Local declaration's arity doesn't match the
                // reference's; but the §2.3 always-available builtin
                // does. Clear the local declaration so Slice S24 can
                // re-resolve cleanly (ref.declaration=nullptr is the
                // sentinel Slice S24 emits), and skip the misleading
                // arity error. Slice S24's own re-resolution will be
                // a no-op for this site, but the ref is left in a
                // state downstream passes can recognise.
                ref.declaration = nullptr;
                // Resolve the generic arguments so downstream passes
                // see them (the error path otherwise leaves the ref
                // half-built).
                ref.genericArgs.clear();
                for (const auto& ga : t.genericArgs) {
                    if (!ga) continue;
                    ref.genericArgs.push_back(resolveType(*ga, scope));
                }
                // fix #7010 (§2.2 arity selection, §2.3, §16.3, v0.340):
                // §2.2 names this exact case — "a non-generic `Counter`
                // and the always-available `Counter<K>` are two names,
                // neither colliding with nor shadowing the other" — so
                // `Range<T>` at a user `record Range` is the BUILTIN
                // `Range<T>`, and the ref must carry the builtin's
                // identity, not merely a null declaration.
                //
                // MEASURED before this arm, at `record Range(Lo, Hi)` +
                // `var xs: Range<int> := r` (r the user record): the ref
                // reached the typecheck pass as a Named with
                // `declaration == nullptr`, so EVERY identity test keyed
                // on `builtinClassSym("Range")` missed it —
                //   * the §16.3 `T` restriction never ran (`Range<bool>`,
                //     `Range<float>`, `Range<string>` all accepted; the
                //     same spellings without a user `Range` are rejected
                //     with §16.3's diagnostic), and
                //   * `var xs: Range<int> := r` was accepted, because the
                //     identity-conversion test compares declarations and
                //     two null declarations compare equal, so the user
                //     RECORD was taken as a `Range<int>`.
                // The counter `Set` shows why the arm cannot be narrowed to
                // `Range` alone: `record Set(V)` + `Set<bool>` is likewise
                // accepted (MEASURED on the base, unchanged by this commit —
                // `Set<T>`'s hashability rule is §3.6/§8.3, not an
                // element-type restriction, so that one is a separate gap).
                // `Set`'s own TypeRef shape is already CONSISTENT across both
                // paths, because the always-available generic collections
                // carry `declaration = nullptr` with or without a shadowing
                // declaration. `Range` is the outlier precisely because §16.3
                // requires its pointer-equality stamp, and `Ptr` and the
                // synthesized interfaces need theirs for the same reason.
                //
                // The stamp is exactly what Slice S24 applies for the
                // same names on the no-shadowing path (`first == "Range"`
                // → `ctx_.builtinClassSym("Range")`, its `Ptr` and
                // synthesized-interface siblings), so both spellings now
                // produce ONE TypeRef shape. The §16.3 element check is
                // duplicated here rather than shared because S24's copy
                // sits in a different translation-unit-local helper and
                // this arm runs after S24 in the same pass.
                std::string_view headName = t.name->parts.front();
                if (headName == "Range") {
                    ref.declaration = ctx_.builtinClassSym("Range");
                    // §16.3 (v0.340): T is restricted to the integer types
                    // and `char`. `ref.genericArgs[0]` is post-resolution
                    // (the loop above), so the predicate reads a resolved
                    // TypeRef; an unresolved forward reference is null and
                    // keeps the predicate's null-tolerant contract, the
                    // downstream use re-erroring.
                    if (!ref.genericArgs.empty() &&
                        !isValidRangeElementType(ref.genericArgs[0])) {
                        ctx_.diagnostics().report(
                            Severity::Error, t.span.begin,
                            std::string("`Range<T>` requires T to be one of "
                                        "the integer types or `char` \xe2\x80\x94 "
                                        "got `") +
                                rangeElementTypeName(ref.genericArgs[0]) +
                                "` (\xc2\xa7""16.3)");
                    }
                } else if (headName == "Ptr") {
                    // §10.5 / stdlib §5: `Ptr<T>` is a compiler-intrinsic
                    // record; the sibling of the `Range` arm in Slice S24.
                    ref.declaration = ctx_.builtinClassSym("Ptr");
                    // §32.12 clause 1 (v0.370): the same RECORDING the
                    // no-shadowing path above makes — the two paths reach
                    // the same builtin identity, so they must reach the same
                    // verdict. The decision is the one deferred pass
                    // (`checkPtrPointeeSites`), not this one.
                    if (!ref.genericArgs.empty())
                        recordPtrPointeeSite(t, ref.genericArgs[0]);
                } else if (SemaContext::isSynthesizedBuiltinInterfaceName(
                               headName)) {
                    ref.declaration = ctx_.builtinInterfaceSym(headName);
                } else if (headName == "Counter") {
                    // stdlib §4.20 (#8472, v0.360), §2.2: "a non-generic
                    // `Counter` and the always-available `Counter<K>` are two
                    // names" — the redirected ref is the Counter VIEW, the
                    // same shape Slice S24 records on the no-shadowing path
                    // (applied after the argument loop below).
                    counterRedirect = true;
                }
            } else {
                ctx_.diagnostics().report(
                    Severity::Error, t.span.begin,
                    "generic-argument count does not match type's "
                    "generic-parameter count");
            }
        }
    }
    for (const auto& ga : t.genericArgs) {
        if (!ga) continue;
        TypeRef* arg = resolveType(*ga, scope);
        ref.genericArgs.push_back(arg);
    }
    if (counterRedirect && !ref.genericArgs.empty()) {
        // stdlib §4.20 (#8472): `Counter<K>` is `[K, int]` over the
        // Dictionary machinery, exactly as Slice S24 builds it.
        ref.genericArgs.resize(1);
        ref.genericArgs.push_back(
            ctx_.primitiveTypeRef(PrimitiveType::Int, false));
        ref.aliasResolvedHead = "Dictionary";
        ref.counterView = true;
    }
    // §14.2 / Appendix C.4: validate that each supplied type argument
    // satisfies the constraints declared on its type parameter. Only for a
    // resolved user TypeSymbol whose arity matches (a mismatch is already
    // diagnosed above; checking a misaligned arg list would be noise).
    //
    // fix #11440 (§14.1 / §14.2 / §2.2 / §2.7 rule 2, v0.377): the site work
    // is asked of the QUALIFIED spellings too, through the SAME helper — the
    // §14.2 constraint check — so the two spellings of one reference cannot
    // disagree about it.
    checkInstantiationSite(t, tsym, ref.genericArgs, scope);
    // fix #4582: the ONE shared recorder, made by the BARE spelling's own
    // site work. (The QUALIFIED spelling's recording is fix #11099's
    // follow-up — commit 465579288 — which is ALREADY in this tree, in the
    // module-prefix arm; this commit adds only the §14.2 check there, so the
    // two compose and neither duplicates the other.)
    if (tsym && !t.genericArgs.empty() &&
        t.genericArgs.size() == tsym->genericParams.size()) {
        std::vector<const ast::Type*> argAsts;
        argAsts.reserve(t.genericArgs.size());
        for (const auto& ga : t.genericArgs)
            if (ga) argAsts.push_back(ga.get());
        recordGenericInstantiation(tsym, ref.genericArgs, argAsts,
                                   /*siteType=*/&t, /*siteKey=*/&t,
                                   t.span.begin);
    }
}

void Resolver::collectLocalTypeNamesIn(
    const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    for (const auto& s : body) {
        if (!s) continue;
        if (auto* ltd = dynamic_cast<const ast::LocalTypeDecl*>(s.get())) {
            if (ltd->decl && !ltd->decl->name.empty())
                localTypeNamesInDecl_.emplace_back(ltd->decl->name);
        }
    }
}

void Resolver::resolveTypesInBody(
    const std::vector<std::unique_ptr<ast::Stmt>>& body, Scope* scope) {
    // §21.10 member-signature rule: statements are BODY positions — a local
    // variable ascription, `new`, a cast, a type pattern — where the local
    // type's name IS in scope (§21.10's "body positions" list). Clearing the
    // signature flag here, once, is what keeps a local type's ordinary in-body
    // use admissible; see inMemberSignature_'s declaration comment.
    const bool savedInSig = inMemberSignature_;
    inMemberSignature_ = false;
    for (const auto& s : body) {
        if (s) resolveTypesInStmt(*s, scope);
    }
    inMemberSignature_ = savedInSig;
}

// §21.10 (v0.334): walk `body` with the scope-extent of the statement block
// that encloses it set to `blockEndOffset` — the "end of the innermost
// enclosing statement block" a local type declared inside leaves scope at.
// Restores the caller's extent on the way out, so a nested block does not
// widen or narrow its parent's. A zero `blockEndOffset` means "extent unknown
// here" and leaves the tracked value alone (TypeSymbol::localScopeEndOffset
// then reads as "cannot prove out of scope", which admits).
void Resolver::resolveTypesInNestedBlock(
    const std::vector<std::unique_ptr<ast::Stmt>>& body, Scope* scope,
    std::uint32_t blockEndOffset) {
    if (!blockEndOffset) {
        resolveTypesInBody(body, scope);
        return;
    }
    const std::uint32_t saved = currentBlockEndOffset_;
    currentBlockEndOffset_ = blockEndOffset;
    resolveTypesInBody(body, scope);
    currentBlockEndOffset_ = saved;
}

void Resolver::resolveTypesInStmt(const ast::Stmt& s, Scope* scope) {
    if (auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
        if (ld->type) resolveType(*ld->type, scope);
        if (ld->initializer) resolveTypesInExpr(*ld->initializer, scope);
        // fix #5111 (§14.6, v0.307): record this `var`-local's AST node in
        // the Resolver-private `currentAnnotatedLocals_` side table (keyed
        // by name), so a later self-recursive call through it
        // (`p.Go<...>(...)`) is found by
        // resolveGenericSelfEdgeReceiverType's variable-receiver lookup —
        // see currentAnnotatedLocals_'s own comment for why this is a plain
        // map and NOT a Symbol inserted into `scope` (a first attempt did
        // that and non-author review measured it created a second,
        // null-declType LocalSymbol per local, corrupting unrelated
        // by-name lookups in ExprTypecheck). Before this, no local-variable
        // receiver was ever found and an expanding generic self-call
        // through one hung the compiler instead of being rejected
        // (#5045/#5082's residual). Only an explicitly `: Type`-annotated
        // local is recorded: an unannotated one's type isn't known until
        // ExprTypecheck's inference, and resolveGenericSelfEdgeReceiverType
        // only ever reads `ld->type`/`lc->type` (never an inferred type),
        // so an unannotated local would resolve to null there regardless.
        if (ld->type) currentAnnotatedLocals_[ld->name] = ld;
        return;
    }
    if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
        if (lc->type) resolveType(*lc->type, scope);
        if (lc->value) resolveTypesInExpr(*lc->value, scope);
        // fix #5111 (§14.6, v0.307): same recording for a `const` local —
        // see the `var` arm above for the full rationale.
        if (lc->type) currentAnnotatedLocals_[lc->name] = lc;
        return;
    }
    if (auto* localType = dynamic_cast<const ast::LocalTypeDecl*>(&s)) {
        // §21.10: a `record` or `enum` declaration in statement position.
        // Create the TypeSymbol via collectTypeDecl and add it to
        // ctx_.module()->children so that (a) resolveNamed can find it during
        // this pass (for `var p := new Point(1, 2)` and for field types like
        // `Inner: Point` in a later local type), and (b) ExprTC's later pass
        // can find it and skip creating a duplicate symbol.
        if (!scope) return;
        // §21.10 "Scope and name discipline": "The declared name may not
        // shadow any type name visible at the declaration point … nor collide
        // with another declaration in the same body's declaration space."
        //
        // "Visible at its declaration point" is the whole question, and it is
        // NOT the same as "present in ctx_.module()->children". Local types
        // register there for the whole module (see below), so a same-named
        // entry may belong to a SIBLING method's local type — and §21.10
        // explicitly admits that case: "Two different methods may each declare
        // `record Row(…)`: the names never meet, and the types are distinct."
        // Rejecting it would be a false positive on an admitted program.
        //
        // So visibility is decided per candidate:
        //   * a module-level type is visible from everywhere (§2.7 rule 1), and
        //   * a local type is visible only within its own recorded scope
        //     extent (currentBlockEndOffset_, below) — a sibling method's is
        //     out of extent at this point and so does not collide.
        //
        // §21.10 states the collision as an error ("a trap, not a
        // convenience"), so this diagnoses rather than picking a winner. The
        // pre-existing behavior REUSED the colliding symbol — the loop below
        // adopts any same-named TypeSymbol — which silently made the local
        // declaration a reference to the module-level type: `record Row(A)`
        // beside a module-level `record Row(B)` produced one `Row` with the
        // module's fields, and `new Row(...)` in the local body type-checked
        // against the WRONG parameter list.
        const std::uint32_t declOffset = localType->decl->span.begin.offset;
        auto visibleTypeNameAt = [&](std::string_view name) -> bool {
            if (Symbol* visible = lookupName(name, scope)) {
                // Only a TYPE name is a collision under this clause; a local
                // variable or a type parameter sharing the name is §21.1's
                // *Local names* territory, reported by its own rule.
                return dynamic_cast<TypeSymbol*>(visible) != nullptr ||
                       dynamic_cast<TypeAliasSymbol*>(visible) != nullptr;
            }
            if (!ctx_.module()) return false;
            for (Symbol* child : ctx_.module()->children) {
                auto* ts = dynamic_cast<TypeSymbol*>(child);
                if (!ts || ts->name != name) continue;
                // A module-level type is visible here. A local type is only
                // visible while this declaration point is inside its own
                // block extent; §21.10's two-methods rule is what that
                // exclusion buys. A local type with no recorded extent falls
                // through as visible (the conservative direction).
                if (ts->isLocalType && ts->localScopeEndOffset &&
                    declOffset > ts->localScopeEndOffset)
                    continue;
                return true;
            }
            return false;
        };
        bool shadowsVisibleType =
            visibleTypeNameAt(localType->decl->name);
        if (shadowsVisibleType) {
            ctx_.diagnostics().report(
                Severity::Error, localType->decl->span.begin,
                std::string("local type `") +
                    std::string(localType->decl->name) +
                    "` shadows a type name visible at its declaration point "
                    "— a local type may not shadow an already-visible type "
                    "name (§21.10); choose a different name for the local "
                    "type");
            // Still collect and register below: the body is walked so later
            // diagnostics in it are reported rather than cascading, and the
            // program is rejected by the error above either way.
        }
        // Find the TypeSymbol for this name among module children, if one is
        // already registered AND in scope at this declaration point.
        //
        // The scope test is load-bearing for §21.10's "Two different methods
        // may each declare `record Row(…)` … the types are distinct": adopting
        // a SIBLING method's `Row` merged the two declarations into one type,
        // so the second method's `record Row(Other: int)` produced a `Row`
        // carrying the FIRST method's fields and `new Row(1)` type-checked
        // against the wrong parameter list (measured: `.Other` was reported as
        // a missing member). Each declaration is per-declaration identity
        // (§21.10 "Semantics — an ordinary nominal type"), so an out-of-extent
        // sibling is skipped and a FRESH symbol is created below.
        TypeSymbol* tsym = nullptr;
        if (ctx_.module()) {
            for (Symbol* child : ctx_.module()->children) {
                auto* ts = dynamic_cast<TypeSymbol*>(child);
                if (!ts || ts->name != localType->decl->name) continue;
                if (ts->isLocalType && ts->localScopeEndOffset &&
                    declOffset > ts->localScopeEndOffset)
                    continue;
                tsym = ts;
                break;
            }
        }
        // If not found, create it via collectTypeDecl and register.
        if (!tsym) {
            const TypeSymbol* owner =
                typeBodyScopes_.empty() ? nullptr : typeBodyScopes_.back().second;
            tsym = collectTypeDecl(*localType->decl, ctx_, kModuleScope, {},
                                   owner,
                                   localTypePlace(owner, localType->decl->name));
            if (tsym) {
                tsym->isLocalType = true;
                // §21.10: record where this name's scope ENDS — the end of the
                // innermost enclosing statement block (currentBlockEndOffset_).
                // resolveNamed's module-children fallback consults it, which is
                // what keeps a block-scoped name from resolving for the rest of
                // the module (and, before this, from a LATER METHOD).
                tsym->localScopeEndOffset = currentBlockEndOffset_;
                if (ctx_.module()) {
                    ctx_.module()->children.push_back(tsym);
                }
            }
        }
        // Walk members: resolve field types and any nested types' members.
        //
        // §21.10 "Restrictions (v1)": "A local type may not reference an
        // enclosing generic parameter (an enclosing method's or class's `T`)."
        // inLocalTypeMembers_ turns resolveNamed's generic-param-marker branch
        // into that diagnostic for every field/signature type below. The flag
        // covers `members`; the POSITIONAL field types are resolved here too,
        // which the pre-existing walk did not do at all — `record Cell(Item: T)`
        // never had its `Item` type resolved, so neither this rule nor any other
        // could see it (a local record's field type naming a nonexistent type
        // compiled clean). Positional fields are a record's primary field
        // surface, so skipping them left the majority of a local record
        // unchecked.
        Resolver::Scope typeScope;
        typeScope.parent = scope;
        // fix #6411 (§11.3 + §21.10, v0.338): register the LOCAL type's own
        // nested types in its body scope, exactly as `resolveTypeDecl`'s
        // §11.3/#482 loop does for a module-level or §11.6 nested type.
        //
        // THE DEFECT, and why it is this loop's absence. §11.3's registration
        // loop lives in `resolveTypeDecl`, and a §21.10 local type never enters
        // `resolveTypeDecl` — this arm is where a local type's body is walked.
        // So a nested type declared inside a local record was entered into NO
        // symbol table at all: its name neither RESOLVED nor BLOCKED inside the
        // local record's body, and a bare `Box` there bound the module-level
        // `Box` instead. MEASURED (bezelc in this lane worktree at
        // 863d6c6b): a local `record Inner` carrying `public record Box(W:
        // int);` and `public method Get(): Box` reported "no member `W` on type
        // `Box` (§11.3, §12.1)" — pointing at the module-level declaration the
        // user never wrote and never referred to, which sends the reader
        // looking at the wrong type entirely. A §11.6 nested type's own nested
        // type binds correctly, so the member-kind cross product was missing a
        // local-type row, not the rule.
        //
        // §11.3 puts the loop where it is, and §21.10 does not exempt a local
        // type from it. §21.10 "Scope and name discipline": "Inside the local
        // type's OWN MEMBER BODIES, a bare name reaches the static members AND
        // NESTED TYPES of the type whose body declares it …". That sentence is
        // about the chain a local type's body sees, but the nested types the
        // sentence names are a local type's own members, and §11.3 is what
        // makes a type's nested types members of it — so a local type's nested
        // types are reachable by bare name in exactly the way §11.6's are.
        //
        // ORDER, and it is load-bearing. This loop runs BEFORE the member walk
        // below, as `resolveTypeDecl` runs it before that type's member walk —
        // so a nested type declared BELOW the member that names it is still
        // visible, which is what makes the local type order-independent the way
        // a §11.6 nested type already is. Running it after would leave
        // `record Box(W: int)` BELOW `method Get(): Box` resolving to the
        // module-level `Box` and nothing else.
        //
        // It must be the SAME registration `resolveTypeDecl` performs: the real
        // `NestedTypeSymbol*`, not the nullptr marker. Storing nullptr collides
        // with the generic-parameter marker, and `resolveNamed` then reads a
        // single-part reference as "generic param" with `declaration = nullptr`
        // — an unspecialized layout shared by every instantiation (#3584's
        // class of defect).
        for (const auto& m : localType->decl->members) {
            const auto* nt =
                dynamic_cast<const ast::NestedTypeMember*>(m.get());
            if (!nt || !nt->decl) continue;
            NestedTypeSymbol* nts = nullptr;
            if (tsym) {
                for (Symbol* ms : tsym->members) {
                    auto* candidate =
                        dynamic_cast<NestedTypeSymbol*>(ms);
                    if (candidate && candidate->name == nt->decl->name) {
                        nts = candidate;
                        break;
                    }
                }
            }
            // Only register an actual NestedTypeSymbol*. A nullptr marker collides
            // with the generic-param nullptr sentinel, and resolveNamed's
            // generic-param check would then misidentify a local type's nested
            // type as a generic parameter. A local type (LocalTypeSymbol) is not
            // registered here; it is reached via its qualified path
            // (e.g. Inner.Deep.Box) rather than by bare name.
            if (nts) {
                typeScope.names[nt->decl->name] = nts;
            }
        }
        // fix #6401 (§21.10 + §2.7 "Through nesting", v0.338): pair this body
        // scope with the local type it belongs to, exactly as `resolveTypeDecl`
        // does for a module-level or nested type. Without the pairing the local
        // type is not a LINK of §2.7's enclosing chain at all, so a bare
        // TYPE-name search started inside one of its member bodies sailed past
        // its own members and reached a same-named module declaration — the
        // silent acceptance §2.7's stop sentence exists to prevent. §21.10 puts
        // this chain in scope explicitly ("a bare name reaches the static
        // members and nested types of the type whose body declares it, and of
        // that type's enclosing types, by §2.7's Through nesting"), so the
        // local type is the innermost link and the declaring type the next one.
        //
        // The scope itself carries no GENERIC-PARAMETER names, and that is not
        // what this pairing is for: `lookupBareTypeName` asks "did the TYPE
        // whose body this scope belongs to DECLARE a member of that name", not
        // "did this scope carry the name". A local type registers no generic
        // parameters here — it declares none (§21.10 Restrictions (v1)) — and
        // since fix #6411 it DOES register its own nested types, above. The two
        // are independent: a name in this scope is the ANSWER and short-circuits
        // the walk; a name on the paired TypeSymbol is a BLOCKER the walk
        // consults. Registering nested types here adds answers, not blockers.
        //
        // ⚠ WHAT THE PAIRING ITSELF DOES *NOT* FIX, so nothing above may claim
        // it does. A `NestedTypeSymbol` link does not block the search (§2.7
        // admits a nested type by bare name), so pairing the local type
        // cannot make a nested type of the name an error here. Whether a nested
        // type declared INSIDE a local record is reachable by bare name is a
        // SEPARATE question, and it was a separate, pre-existing defect: §11.3's
        // registration loop runs in `resolveTypeDecl`, which a local type never
        // enters, so that nested type was registered neither in the local type's
        // body scope nor as a member link. MEASURED then: one spelling REJECTED
        // (`no member W on type Box`) and another COMPILED CLEAN while silently
        // binding a module-level `Box`, ignoring `Inner.Box` entirely; a §11.6
        // nested type's own nested type bound correctly, so the member-kind
        // cross product had a local-type row missing, not a rule that needed
        // restating. That defect was #6411, and it is fixed by the registration
        // loop above — which is REGISTRATION, a different rule from this
        // PAIRING. #6425 (the local-type comment about nested member types
        // "following their own rules") is a separate comment-correction item and
        // is not addressed here.
        //
        // ⚠ `typeScope` is a STACK object: the push below must be popped before
        // this block returns, or the vector keeps a dangling pointer and every
        // later `lookupBareTypeName` compares scopes against freed memory.
        typeBodyScopes_.emplace_back(&typeScope, tsym);
        const bool savedInLocal = inLocalTypeMembers_;
        inLocalTypeMembers_ = true;
        // #6911 (§21.10): the ENCLOSING method's generic parameters are not the
        // local type's own; only a member method's `resolveMember` re-installs
        // its own list, so clear the enclosing one for the whole walk.
        const std::vector<ast::GenericParam>* savedEnclosingMethodParams =
            currentMethodGenericParams_;
        currentMethodGenericParams_ = nullptr;
        // fix #6968: a local type declares no type parameters of its own.
        const std::vector<ast::GenericParam>* savedTypeDeclParams =
            currentTypeDeclGenericParams_;
        currentTypeDeclGenericParams_ = nullptr;
        // #6910 (§21.10 + §9.6): a local record's interface list is part of
        // its declaration ("interface implementation (§9.6) ... computed by
        // their existing rules from the declaration"), but this walk never
        // resolved it, so `tsym->baseTypes` stayed empty and every conversion
        // to, or IComparable<T> requirement on, the local record failed.
        // Mirror the interface half of `resolveTypeDecl`'s header loop: record
        // each resolved base on the symbol. A local enum's first item may be
        // its §10.3 underlying primitive, which is not a base (left as before).
        if (tsym) {
            std::size_t baseIdx = 0;
            for (const auto& bt : localType->decl->baseTypes) {
                const std::size_t idx = baseIdx++;
                if (!bt) continue;
                const bool savedSig = inMemberSignature_;
                inMemberSignature_ = true;
                TypeRef* ref = resolveType(*bt, &typeScope);
                inMemberSignature_ = savedSig;
                if (!ref) continue;
                if (localType->decl->kind == ast::TypeDeclKind::Enum &&
                    idx == 0 && ref->kind == TypeRef::Kind::Primitive)
                    continue;
                if (ref->kind == TypeRef::Kind::Named && ref->declaration) {
                    tsym->baseTypes.push_back(ref->declaration);
                    tsym->baseTypeRefs.push_back(ref);
                } else {
                    tsym->nonSymbolBaseRefs.push_back(ref);
                }
            }
        }
        for (const auto& pf : localType->decl->positionalFields) {
            if (pf.type) resolveType(*pf.type, &typeScope);
            if (pf.defaultValue)
                resolveTypesInExpr(*pf.defaultValue, &typeScope);
        }
        for (const auto& gc : localType->decl->genericConstraints) {
            for (const auto& item : gc.items) {
                if (item.typeArg) resolveType(*item.typeArg, &typeScope);
            }
        }
        for (const auto& m : localType->decl->members) {
            if (!m) continue;
            // fix #9825 (§21.10 + §11.6 + §14.2 + §5.1, v0.361): a type
            // NESTED in a local type is resolved with the local type as its
            // ENCLOSING type.
            //
            // THE DEFECT, and why it is this loop's job. `resolveTypeDecl`
            // resolves a type's base/interface list and RECORDS it on that
            // type's TypeSymbol (`baseTypes`/`baseTypeRefs`), and it finds the
            // symbol through the module-children scan or the
            // `currentOuterType_` member scan in `resolveTypeDecl` itself. A
            // §21.10 local type
            // never opens a `resolveTypeDecl` — its body is walked here — so
            // `currentOuterType_` is the type whose body DECLARES the local
            // type, never the local type itself, and neither scan reaches a
            // type nested inside the local type. MEASURED (bezelc in this lane
            // worktree at bd1506a31): `resolveTypeDecl` reported NO TypeSymbol
            // for the nested class of a local record, with `currentOuterType_`
            // = the declaring class; the list stayed empty, so the nested
            // class conformed to NOTHING and the §5.1 conversion to the
            // interface it lists was rejected — "the returned value has a type
            // that is not implicitly convertible to the target type (§5.1)" —
            // where the SAME declaration nested in a top-level record compiles
            // and prints 9.
            //
            // §21.10 says the nested member types "follow their own rules",
            // and §11.6's rules are the ones a nested type of a MODULE-LEVEL
            // type already follows: its enclosing type is the type that
            // declares it. So the local type IS the enclosing type of the
            // types it declares, and saying so here is what makes
            // `resolveTypeDecl`'s own recovery find the symbol — and with it
            // the recorded interface list, the nested type's own nested types
            // (§11.3's registration loop), and its own generic-parameter
            // context.
            //
            // ⚠ IT IS SET FOR THE NESTED TYPES ONLY, and the restore is
            // immediate. The local type's OTHER members are resolved with
            // `currentOuterType_` = the DECLARING type, which is what §21.10's
            // "accessibility there is that of the body declaring the local
            // type, so the `private` members of the type declaring it count as
            // accessible" (fix #6401) is built on: the declaring type's
            // `private` members must stay visible in the local type's own
            // bodies, and a `currentOuterType_` of the local type would take
            // them out of the §2.7 bare-name search. A nested type's body is
            // a §11.6 body instead, whose enclosing type is the local type —
            // the same shape the module-level case has always had.
            if (tsym &&
                dynamic_cast<const ast::NestedTypeMember*>(m.get())) {
                TypeSymbol* savedOuter = currentOuterType_;
                currentOuterType_ = tsym;
                resolveMember(*m, &typeScope);
                currentOuterType_ = savedOuter;
                continue;
            }
            resolveMember(*m, &typeScope);
        }
        currentMethodGenericParams_ = savedEnclosingMethodParams;
        currentTypeDeclGenericParams_ = savedTypeDeclParams;
        inLocalTypeMembers_ = savedInLocal;
        typeBodyScopes_.pop_back();
        return;
    }
    if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(&s)) {
        if (rs->value) resolveTypesInExpr(*rs->value, scope);
        return;
    }
    if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
        if (es->expr) resolveTypesInExpr(*es->expr, scope);
        return;
    }
    if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
        if (as->target) resolveTypesInExpr(*as->target, scope);
        if (as->value) resolveTypesInExpr(*as->value, scope);
        return;
    }
    if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
        if (ds->value) resolveTypesInExpr(*ds->value, scope);
        return;
    }
    if (auto* tr = dynamic_cast<const ast::ThrowStmt*>(&s)) {
        if (tr->value) resolveTypesInExpr(*tr->value, scope);
        return;
    }
    if (auto* ifs = dynamic_cast<const ast::IfStmt*>(&s)) {
        if (ifs->ifBranch.condition)
            resolveTypesInExpr(*ifs->ifBranch.condition, scope);
        // §21.10: each branch is its own statement block, so a local type
        // declared in one leaves scope at that branch's end — the whole `if`
        // statement's span is the nearest enclosing end each branch has.
        resolveTypesInNestedBlock(ifs->ifBranch.body, scope,
                                  ifs->span.end.offset);
        for (const auto& el : ifs->elifBranches) {
            if (el.condition) resolveTypesInExpr(*el.condition, scope);
            resolveTypesInNestedBlock(el.body, scope, ifs->span.end.offset);
        }
        resolveTypesInNestedBlock(ifs->elseBody, scope, ifs->span.end.offset);
        return;
    }
    if (auto* ws = dynamic_cast<const ast::WhileStmt*>(&s)) {
        if (ws->condition) resolveTypesInExpr(*ws->condition, scope);
        resolveTypesInNestedBlock(ws->body, scope, ws->span.end.offset);
        return;
    }
    if (auto* fs = dynamic_cast<const ast::ForStmt*>(&s)) {
        if (fs->varType) resolveType(*fs->varType, scope);
        if (fs->iterable) {
            // fix #4554 (§16.5, v0.307): an open-ended range literal directly
            // in a `for` iterable position cannot be iterated — the spec
            // requires the compiler to emit a warning at the literal site.
            // Defer the runtime check (a `Range<T>` variable of an open-ended
            // shape raises InvalidOperationException at GetEnumerator) to
            // codegen; only the literal-position case is the compile-time
            // warning §16.5 mandates.
            if (!fs->isAwait) {
                if (auto* re = dynamic_cast<const ast::RangeExpr*>(
                        fs->iterable.get())) {
                    if (!re->lo || !re->hi) {
                        ctx_.diagnostics().report(
                            Severity::Warning, re->span.begin,
                            std::string(
                                "open-ended range literal cannot be iterated "
                                "(\xC2\xA7""16.5)"));
                    }
                }
            }
            resolveTypesInExpr(*fs->iterable, scope);
        }
        if (fs->withExpr) resolveTypesInExpr(*fs->withExpr, scope);
        resolveTypesInNestedBlock(fs->body, scope, fs->span.end.offset);
        return;
    }
    if (auto* dob = dynamic_cast<const ast::DoEndBlock*>(&s)) {
        // §21.10: the `do … end` block IS the statement block a local type
        // declared in it is scoped to.
        resolveTypesInNestedBlock(dob->body, scope, dob->span.end.offset);
        return;
    }
    if (auto* ts = dynamic_cast<const ast::TryStmt*>(&s)) {
        resolveTypesInNestedBlock(ts->body, scope, ts->span.end.offset);
        for (const auto& arm : ts->catches) {
            // Resolve the catch pattern's type(s) and guard, not just the
            // body — else `catch T => …` leaves T with no resolved
            // TypeRef and codegen cannot match the arm.
            for (const auto& ty : arm.types) {
                if (ty) resolveType(*ty, scope);
            }
            if (arm.guard) resolveTypesInExpr(*arm.guard, scope);
            if (arm.body) {
                // A catch arm body is its own block (§31.2), bounded by the
                // whole try statement's extent here.
                const std::uint32_t saved = currentBlockEndOffset_;
                if (ts->span.end.offset)
                    currentBlockEndOffset_ = ts->span.end.offset;
                resolveTypesInStmt(*arm.body, scope);
                currentBlockEndOffset_ = saved;
            }
        }
        resolveTypesInNestedBlock(ts->finallyBody, scope,
                                  ts->span.end.offset);
        return;
    }
    if (auto* is = dynamic_cast<const ast::IncrementStmt*>(&s)) {
        if (is->target) resolveTypesInExpr(*is->target, scope);
        return;
    }
    if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
        if (ys->value) resolveTypesInExpr(*ys->value, scope);
        return;
    }
    // §19: statement-position `case`. Resolve the scrutinee, each arm's
    // pattern type (so a typed binding `var x: T` resolves T), guard, and
    // arm-body statements. Previously CaseStmt was not handled here at all,
    // so a member-access guard over a `var x: T` binding had no resolved
    // member symbol and codegen emitted malformed IR.
    if (auto* cs = dynamic_cast<const ast::CaseStmt*>(&s)) {
        if (cs->scrutinee) resolveTypesInExpr(*cs->scrutinee, scope);
        for (const auto& arm : cs->arms) {
            if (arm.pattern) resolveTypesInPattern(*arm.pattern, scope);
            if (arm.guard) resolveTypesInExpr(*arm.guard, scope);
            if (arm.exprBody) resolveTypesInExpr(*arm.exprBody, scope);
            for (const auto& st : arm.stmts) {
                if (st) resolveTypesInStmt(*st, scope);
            }
        }
        return;
    }
}

void Resolver::resolveTypesInPattern(const ast::Pattern& p, Scope* scope) {
    // §19: a typed binding `var x: T` (BindingPattern) and a primitive type
    // pattern `T` (TypePattern) each carry a Type node that must be resolved
    // so ExprTypecheck can type the bound name / the type test. A
    // DestructuringPattern composes sub-patterns (`Point(var x: T, ...)`),
    // each of which may itself carry a type node, so recurse. This mirrors
    // the catch-arm pattern-type resolution in resolveTypesInStmt (TryStmt).
    if (auto* bp = dynamic_cast<const ast::BindingPattern*>(&p)) {
        if (bp->type) resolveType(*bp->type, scope);
        return;
    }
    if (auto* tp = dynamic_cast<const ast::TypePattern*>(&p)) {
        if (tp->type) resolveType(*tp->type, scope);
        return;
    }
    if (auto* dp = dynamic_cast<const ast::DestructuringPattern*>(&p)) {
        for (const auto& sp : dp->subPatterns) {
            if (sp.pattern) resolveTypesInPattern(*sp.pattern, scope);
        }
        return;
    }
    // §19 / §A (#727): a ConstantPattern in a SCRUTINEE-LESS `case` holds the
    // arm's boolean CONDITION expression (e.g. `x > 5`), whose identifiers must
    // be resolved like any expression. (In the scrutinee form the constants are
    // literals/enum members, for which this recursion is harmless.)
    if (auto* cp = dynamic_cast<const ast::ConstantPattern*>(&p)) {
        for (const auto& c : cp->constants)
            if (c) resolveTypesInExpr(*c, scope);
        return;
    }
    // §19.3 (v0.183, #1584): a heterogeneous alternative list — resolve names
    // in each member (a ConstantPattern member's constant exprs; a range or
    // relational member carries no name node this pass handles, matching the
    // top-level treatment of those kinds).
    if (auto* ap = dynamic_cast<const ast::AltPattern*>(&p)) {
        for (const auto& m : ap->members)
            if (m) resolveTypesInPattern(*m, scope);
        return;
    }
    // fix #4554 (§16.6, v0.307) is handled by the pre-existing emission at
    // src/sema/ExprTypecheck.cpp:9759 (the `checkRangePattern` lambda inside
    // the arm-resolution loop) — that site covers BOTH top-level RangePattern
    // AND members of an AltPattern, while this pass only sees top-level
    // RangePattern. Adding a parallel emission here caused s16_6_0004 to
    // emit the warning twice. The pre-existing site is the canonical one;
    // s16_6_0004 stays KNOWN divergent as a #4626 instance until the
    // runner gains a severity-rendering channel (#4626 ruling, 2026-09-23).
}

// fix #2911 + fix #2962 (§17.4 / §3.6 rule 2, v0.241): see the declarations in
// TypeResolution_impl.hpp.
void Resolver::recordAsTargetSite(const ast::Type& t, SourceLocation loc) {
    if (!currentOuterType_) return;  // module scope: no parameter to bind
    TypeRef* ref = ctx_.resolvedType(t);
    // Only a BARE parameter defers — a concretely-spelled degenerate target is
    // already rejected outright by ExprTypecheck, and every other concrete
    // target is admissible. `isBareGenericParamBinding` is the SAME predicate
    // #2111/#2713 use for "this binding is itself a type parameter" (it also
    // excludes primitives and builtin names, which carry no declaration
    // either).
    if (!isBareGenericParamBinding(ref, &t)) return;
    const std::string_view name = t.name->parts.front();
    // #2713's misattribution guard, mirrored: a generic METHOD may declare a
    // parameter of the same name, SHADOWING the enclosing type's, and nothing
    // forbids it. Inside such a method the name denotes the METHOD's parameter,
    // whose bindings this pass never sees; recording it would validate the
    // method's `T` against the type's and FALSELY REJECT a legal program. A
    // method parameter that does not shadow is skipped by the same test, which
    // is correct for the same reason — and is not a residual here, because
    // ExprTC::checkDeferredAsTargetInstantiations owns exactly that case.
    // fix #2742: one shared predicate (Resolver::nameBoundByCurrentMethod),
    // not a third hand-inlined copy of the loop.
    if (nameBoundByCurrentMethod(name)) return;
    asTargetSites_.push_back({name, currentOuterType_, loc});
}

// fix #5082 (§14.6, v0.307): find a FIELD member declared on `type` or
// inherited through its base-type chain, by name. Mirrors ExprTC::lookupMember
// (ExprTypecheck.cpp)'s BFS shape, but that helper lives on ExprTC and this
// walk is needed from the Resolver's earlier pass (recordGenericMemberSelfEdge
// runs before ExprTC exists for the enclosing method), so it is a small local
// copy rather than a shared one. Interface members never include fields, so
// walking every `baseTypes` entry (not just classes) is harmless: no
// `FieldSymbol` is ever found there.
static FieldSymbol* findFieldInTypeChain(TypeSymbol* type,
                                          std::string_view name) {
    std::vector<TypeSymbol*> frontier{type};
    // fix #10550 (§12.10, v0.361): the same cycle guard as
    // `findInheritedNestedType` above — the base-type chain can CYCLE (two
    // interfaces that inherit from each other), and §12.10 rejects that
    // chain. The walk had no guard, so it followed the cycle without end
    // (MEASURED: the compile never returns). A VISITED SET of declarations is
    // enough: a declaration's fields do not depend on the instantiation it is
    // reached through, and the FIRST visit keeps the walk's order.
    std::unordered_set<TypeSymbol*> seen;
    if (type) seen.insert(type);
    for (std::size_t i = 0; i < frontier.size(); ++i) {
        TypeSymbol* t = frontier[i];
        if (!t) continue;
        for (Symbol* m : t->members) {
            if (auto* fs = dynamic_cast<FieldSymbol*>(m))
                if (fs->name == name) return fs;
        }
        for (TypeSymbol* b : t->baseTypes)
            if (b && seen.insert(b).second) frontier.push_back(b);
    }
    return nullptr;
}

// fix #5082 (§14.6, v0.307): resolve a FieldSymbol's declared type from
// whichever side actually carries it — mirrors the LOCAL/imported split
// `ownedBareTypeParamOfField` (above) and `fieldDeclTypeOf`
// (FieldSymbolAccessors.hpp) each already document: a positional or
// body-declared field's type is on its AST node (`fieldDeclTypeOf` covers
// both), but an IMPORTED field has `decl == nullptr` and no positional param
// either, so its type rides `SemaContext::importedMemberType` instead
// (ModuleLoader's side table, #3149).
static const TypeRef* selfEdgeFieldType(const FieldSymbol& fs,
                                         SemaContext& ctx) {
    if (const ast::Type* t = fieldDeclTypeOf(&fs))
        return ctx.resolvedType(*t);
    return ctx.importedMemberType(&fs);
}

// fix #5082 (§14.6, v0.307): the ONE receiver-type resolver shared by both
// recordGenericMemberSelfEdge overloads below (see their declarations in
// TypeResolution_impl.hpp for what "receiver" means and why an over-recorded
// edge, not an under-recorded one, is the failure mode to avoid). `recv` is
// the expression a `.member<...>`/`?.member<...>` call is accessed on.
//
// R22 integrator review of the original attempt at this fix (268a6c4e,
// p22-5082-c27) found two defects, both fixed here:
//   (1) the resolution DROPPED #5045's e5138578 ParameterSymbol lookup, its
//       `currentMethodDecl_->params` fallback scan, and the receiver
//       identifier's `typeArgs.empty()` guard. All three are preserved
//       below, verbatim in behavior.
//   (2) the field-chain walk accepted ANY `this.a.b` chain rooted at `this`
//       without checking that any link's OWN declared type is the enclosing
//       type — so `this.helper.Go<...>` would be misrecorded as a self-edge
//       even when `helper` is a different type's field that merely happens
//       to declare a same-named, same-arity generic method. This resolver
//       walks the chain FORWARD from the root so each link's real field type
//       gates whether the NEXT link is even consulted; the final link's type
//       is what must equal the enclosing type.
//
// It is also the fix for #5082's title ("variable receivers found only via
// params in ?. arms; fields/locals missed"): before this, the `.` form (the
// MemberAccessExpr arm) found `this`, the type name, and — via `lookupName`
// — a local or parameter, but rejected any field-access chain outright
// (`ma->target` had to BE a bare IdentifierExpr). Both `?.` arms (the
// NullCondMemberExpr arm nested in the CallExpr overload, and the standalone
// NullCondMemberExpr overload used for `other?.M<...>() ?? 0`) found only
// `this`, the type name, and a variable receiver via a direct scan of
// `currentMethodDecl_->params` — never a local, never a field. Routing every
// arm through this one resolver makes all three see locals, params and field
// chains identically.
TypeSymbol* Resolver::resolveGenericSelfEdgeReceiverType(const ast::Expr& recv,
                                                          Scope* scope) {
    // Collect the field-access chain from its OUTERMOST link (closest to the
    // call) down to the root identifier, e.g. `this.a.b` collects ["b", "a"].
    std::vector<std::string_view> fieldChain;
    const ast::Expr* cursor = &recv;
    while (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(cursor)) {
        fieldChain.push_back(ma->member);
        cursor = ma->target.get();
    }

    auto* rootId = dynamic_cast<const ast::IdentifierExpr*>(cursor);
    if (!rootId || !rootId->typeArgs.empty()) return nullptr;

    TypeSymbol* rootType = nullptr;
    if (rootId->name == "this") {
        rootType = currentOuterType_;
    } else if (fieldChain.empty() && rootId->name == currentOuterType_->name) {
        // A type-name-qualified chain (`C.someField.M<...>`) is not a shape
        // either #5045 or #5082 needs to admit — declining it is an
        // under-recording, which is always safe (see the comment above).
        rootType = currentOuterType_;
    } else if (scope) {
        // fix #5045 (§14.6, v0.307): a variable receiver — local or
        // parameter — of the enclosing type is a potential self-recursive
        // call through that variable. Preserved verbatim from e5138578 (the
        // R22 integrator review's point (1)): both the `LocalSymbol`/
        // `ParameterSymbol` lookup via `lookupName` AND the direct
        // `currentMethodDecl_->params` fallback (scope may not contain the
        // method's own formals at this point in the walk) must survive.
        Symbol* sym = lookupName(rootId->name, scope);
        const TypeRef* recvType = nullptr;
        if (sym) {
            if (auto* ls = dynamic_cast<LocalSymbol*>(sym)) {
                if (auto* ld = dynamic_cast<const ast::LocalDecl*>(ls->decl))
                    recvType = ld->type ? ctx_.resolvedType(*ld->type) : nullptr;
                // §21.1 / §14.6 (v0.307, #3591 family): a `const` local is a
                // different AST node (LocalConstDecl) but the same alias of a
                // value of the enclosing type.
                else if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(
                             ls->decl))
                    recvType = lc->type ? ctx_.resolvedType(*lc->type) : nullptr;
            } else if (auto* ps = dynamic_cast<ParameterSymbol*>(sym)) {
                recvType = ps->resolvedDeclType;
                if (!recvType && ps->declType)
                    recvType = ctx_.resolvedType(*ps->declType);
            }
        }
        // Also check method parameters directly — scope may not contain them.
        if (!recvType && currentMethodDecl_) {
            for (const auto& param : currentMethodDecl_->params) {
                if (param.name == rootId->name) {
                    recvType = param.type ? ctx_.resolvedType(*param.type)
                                          : nullptr;
                    break;
                }
            }
        }
        // fix #5111 (§14.6, v0.307): a LOCAL variable receiver — `lookupName`
        // above can never find one (Resolver registers no LocalSymbol; see
        // currentAnnotatedLocals_'s own comment for why this is a private
        // side table rather than a Symbol). Consult the annotated-locals
        // recorded so far, in statement order, by resolveTypesInStmt.
        if (!recvType) {
            auto it = currentAnnotatedLocals_.find(rootId->name);
            if (it != currentAnnotatedLocals_.end()) {
                if (auto* ld = dynamic_cast<const ast::LocalDecl*>(it->second))
                    recvType = ld->type ? ctx_.resolvedType(*ld->type) : nullptr;
                else if (auto* lc =
                             dynamic_cast<const ast::LocalConstDecl*>(it->second))
                    recvType = lc->type ? ctx_.resolvedType(*lc->type) : nullptr;
            }
        }
        if (recvType && recvType->kind == TypeRef::Kind::Named)
            rootType = recvType->declaration;
    }
    if (!rootType) return nullptr;

    // fix #5082 (§14.6, v0.307), review point (2): walk the field chain
    // FORWARD from the root, checking each link is a real field and
    // threading ITS OWN declared type to the next link — a chain through an
    // unrelated type's field (`this.helper.Go<...>` where `helper` is a
    // DIFFERENT class) must fail here rather than being accepted just
    // because the chain happens to start at `this`.
    TypeSymbol* cur = rootType;
    for (auto it = fieldChain.rbegin(); it != fieldChain.rend(); ++it) {
        if (!cur) return nullptr;
        FieldSymbol* fs = findFieldInTypeChain(cur, *it);
        if (!fs) return nullptr;
        const TypeRef* fieldType = selfEdgeFieldType(*fs, ctx_);
        cur = (fieldType && fieldType->kind == TypeRef::Kind::Named)
                  ? fieldType->declaration
                  : nullptr;
    }
    return cur;
}

// §14.6 (v0.262, #3271): record `call` as a generic member's SELF-edge when
// its callee spells the enclosing generic method's own name with explicit type
// arguments. The four admitted spellings are the four ways a member can name
// itself without going through another declaration:
//
//     M<...>(…)        — unqualified, the ordinary self-recursive call
//     this.M<...>(…)   — instance-qualified
//     C.M<...>(…)      — enclosing-type-qualified (the only spelling a static
//                        member of `static class C` can use besides the bare one)
//     v.M<...>(…)      — through a variable/field `v` whose declared type is
//                        the enclosing type (fix #5045, fix #5082)
//
// Anything else — a call through an unrelated type, an interface, a base
// projection, or another declaration — is NOT recorded. §14.6's rule is
// per-edge over a strongly-connected component, and a direct self-loop is the
// one edge class whose SCC membership is decidable without a resolved call
// graph: a self-loop is unconditionally inside its own component. Every other
// member edge needs the call graph and is the recorded residual (see
// checkExpandingGenericMemberEdges in TypeResolution_Checks.cpp).
//
// Recording is deliberately generous and the VERDICT is where the guards live
// (the overload guard in particular) — recording is side-effect-free, so an
// over-recorded edge costs a vector entry and nothing else. (An over-
// ACCEPTED receiver is a different failure mode — see
// resolveGenericSelfEdgeReceiverType's own comment.)
void Resolver::recordGenericMemberSelfEdge(const ast::CallExpr& call, Scope* scope) {
    if (!currentMethodDecl_ || !currentOuterType_) return;
    // Only a GENERIC member has a self-edge to constrain: a non-generic
    // member's edges attach to its declaring type's node (§14.6), and those
    // are already carried by instantiations_.
    const std::size_t arity = currentMethodDecl_->genericParams.size();
    if (arity == 0) return;
    if (!call.callee) return;

    const std::vector<std::unique_ptr<ast::Type>>* typeArgs = nullptr;
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(call.callee.get())) {
        if (id->name != currentMethodDecl_->name) return;
        typeArgs = &id->typeArgs;
    } else if (auto* ma =
                   dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get())) {
        if (ma->member != currentMethodDecl_->name) return;
        // fix #5082 (§14.6, v0.307): the receiver may be `this`, the
        // enclosing type's own name, a local/parameter of the enclosing
        // type, or a field-access chain (`this.a.b`) whose final link is
        // typed as the enclosing type — see
        // resolveGenericSelfEdgeReceiverType.
        if (!ma->target ||
            resolveGenericSelfEdgeReceiverType(*ma->target, scope) !=
                currentOuterType_)
            return;
        typeArgs = &ma->typeArgs;
    } else if (auto* nc = dynamic_cast<const ast::NullCondMemberExpr*>(
                   call.callee.get())) {
        // fix #5027 (§14.6, v0.307): `this?.M<...>(...)` is a fourth spelling
        // of the same self-loop as `this.M<...>(...)` — `this` is never null
        // (§7.9), so the `?.` is a no-op wrapper around the identical access,
        // yet this branch previously handled only MemberAccessExpr (the `.`
        // form) and IdentifierExpr (the unqualified form), so the edge went
        // unrecorded and the expanding-instantiation check never ran on it.
        // MEASURED: `this?.Go<Pair<T, T>>(p)` inside `Go<T>` compiled past
        // sema and hung the compiler in monomorphization (unbounded
        // specialization family, the same pre-#3271 failure mode) rather
        // than being rejected like its `this.Go<Pair<T, T>>(p)` twin.
        // Unlike MemberAccessExpr, the enclosing-type-qualified spelling
        // (`C.M<...>`) has no `?.` counterpart: a type name is not a value
        // that can be null, so only `this` is admitted here (via
        // resolveGenericSelfEdgeReceiverType, same as the `.` arm above).
        //
        // fix #5082 (§14.6, v0.307): this arm previously found only `this`
        // and a variable via a direct `currentMethodDecl_->params` scan — no
        // locals, no fields. Route through the shared resolver so it matches
        // the `.` arm exactly.
        if (nc->member != currentMethodDecl_->name) return;
        if (!nc->target ||
            resolveGenericSelfEdgeReceiverType(*nc->target, scope) !=
                currentOuterType_)
            return;
        typeArgs = &nc->typeArgs;
    } else {
        return;
    }
    // The spelled type-argument count must match the member's declared arity,
    // or the callee is some other member (or an error reported elsewhere).
    if (!typeArgs || typeArgs->size() != arity) return;

    GenericMemberEdge edge;
    edge.enclosingType = currentOuterType_;
    edge.source = currentMethodDecl_;
    edge.loc = call.span.begin.line != 0 ? call.span.begin
                                         : currentMethodDecl_->span.begin;
    for (const auto& ta : *typeArgs) {
        edge.argRefs.push_back(ta ? ctx_.resolvedType(*ta) : nullptr);
        edge.argAsts.push_back(ta.get());
    }
    genericMemberEdges_.push_back(std::move(edge));
}

// fix #5045 (§14.6, v0.307): overload for NullCondMemberExpr, which is the
// callee inside a NullCondCallExpr (the `?.` form). The logic is identical to
// the NullCondMemberExpr branch inside the CallExpr overload, but wrapped in
// its own free function so the NullCondCallExpr arm can call it directly.
void Resolver::recordGenericMemberSelfEdge(const ast::NullCondMemberExpr& ncm,
                                          Scope* scope) {
    if (!currentMethodDecl_ || !currentOuterType_) return;
    const std::size_t arity = currentMethodDecl_->genericParams.size();
    if (arity == 0) return;

    if (ncm.member != currentMethodDecl_->name) return;
    // fix #5082 (§14.6, v0.307): this standalone overload previously found
    // only `this`, the type name, and a variable via a direct
    // `currentMethodDecl_->params` scan — no locals, no fields (#5082's
    // title's "?. arms" half). Route through the shared resolver so
    // `other?.Go<...>() ?? 0` finds a local/field receiver exactly as the
    // `.` and nested-`?.` arms above now do.
    if (!ncm.target ||
        resolveGenericSelfEdgeReceiverType(*ncm.target, scope) !=
            currentOuterType_)
        return;

    const std::vector<std::unique_ptr<ast::Type>>* typeArgs = &ncm.typeArgs;
    if (!typeArgs || typeArgs->size() != arity) return;

    GenericMemberEdge edge;
    edge.enclosingType = currentOuterType_;
    edge.source = currentMethodDecl_;
    edge.loc = ncm.span.begin.line != 0 ? ncm.span.begin
                                        : currentMethodDecl_->span.begin;
    for (const auto& ta : *typeArgs) {
        edge.argRefs.push_back(ta ? ctx_.resolvedType(*ta) : nullptr);
        edge.argAsts.push_back(ta.get());
    }
    genericMemberEdges_.push_back(std::move(edge));
}

void Resolver::resolveTypesInExpr(const ast::Expr& e, Scope* scope) {
    // §21.10 member-signature rule: an EXPRESSION is a body position, reached
    // from a member body, a contract clause, a parameter default or an
    // initializer — none of which the rule's parameter/return/field/
    // generic-constraint/base list names. Clear the signature flag on the same
    // lifetime resolveTypesInBody clears it, so a `new Row(...)` or a
    // `lambda(r: Row) => …` inside a body is never read as a signature.
    //
    // This function recurses into itself, so a nested call re-saves the
    // already-clear value and restores it — redundant but exact.
    const bool savedInSig = inMemberSignature_;
    inMemberSignature_ = false;
    // fix #4554 (§16.4, v0.307): when a `RangeExpr` carries a `step` and all
    // three of `lo`, `hi`, `step` are compile-time-constant integer expressions,
    // the iteration's direction can be proven at compile time. A range whose
    // direction (ascending when lo <= hi, descending when lo >= hi) disagrees
    // with its step's sign produces an empty iteration — emit the §16.4
    // "empty iteration" warning. Only fires on provably-constant ranges;
    // runtime-computed steps are intentionally left alone because a sign
    // mismatch there may be intentional (the value depends on input).
    //
    // §16.4 has an explicit equal-bounds exception: `lo..hi` with lo == hi
    // yields exactly one value regardless of step sign (§16.6, inclusive
    // equal-bounds); `lo..<hi` with lo == hi is empty regardless of step
    // sign (§16.6, half-open equal-bounds). Encode that here so neither
    // shape produces a false-positive warning.
    if (auto* re = dynamic_cast<const ast::RangeExpr*>(&e)) {
        if (re->lo && re->hi && re->step) {
            auto loV = foldIntConstExpr(*re->lo, scope, 0);
            auto hiV = foldIntConstExpr(*re->hi, scope, 0);
            auto stV = foldIntConstExpr(*re->step, scope, 0);
            if (loV && hiV && stV && *stV != 0) {
                bool empty;
                if (re->inclusive) {
                    // `lo..hi` ascending with step<0, OR descending with step>0.
                    // Equal bounds (lo == hi): one value, NOT empty.
                    empty = (*loV < *hiV && *stV < 0) ||
                            (*loV > *hiV && *stV > 0);
                } else {
                    // `lo..<hi` ascending (lo >= hi) with step>0, OR
                    // descending (lo < hi) with step<0. Equal bounds
                    // (lo == hi): empty for any step (hi excluded).
                    empty = (*loV < *hiV && *stV < 0) ||
                            (*loV >= *hiV && *stV > 0);
                }
                if (empty) {
                    ctx_.diagnostics().report(
                        Severity::Warning, re->span.begin,
                        "this range produces an empty iteration — "
                        "the range's direction (lo " +
                            std::string(*loV <= *hiV ? "<=" : ">=") +
                            " hi) disagrees with the step's sign "
                            "(\xC2\xA7""16.4)");
                }
            }
        }
        // Recurse into the children so the bounds / step are themselves
        // type-resolved.
        if (re->lo) resolveTypesInExpr(*re->lo, scope);
        if (re->hi) resolveTypesInExpr(*re->hi, scope);
        if (re->step) resolveTypesInExpr(*re->step, scope);
        return;
    }
    // First handle expressions that own a Type node directly.
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(&e)) {
        if (ne->type) resolveType(*ne->type, scope);
        for (const auto& a : ne->args) {
            if (a.value) resolveTypesInExpr(*a.value, scope);
        }
        return;
    }
    if (auto* te = dynamic_cast<const ast::TypeTestExpr*>(&e)) {
        if (te->testType) resolveType(*te->testType, scope);
        // fix #2911 + fix #2962 (§17.4 / §3.6 rule 2, v0.241): `as` at a bare
        // TYPE-parameter target defers to the enclosing generic's instantiation
        // sites (checkAsTargetInstantiations). `is` / `is not` are deliberately
        // NOT recorded: §17.4 rejects only the operator whose result type must
        // exist and be informative, and §12.7's type TEST at those same targets
        // is exactly the remedy the diagnostic names.
        if (te->op == "as" && te->testType)
            recordAsTargetSite(*te->testType, e.span.begin);
        if (te->operand) resolveTypesInExpr(*te->operand, scope);
        return;
    }
    if (auto* to = dynamic_cast<const ast::TypeOfExpr*>(&e)) {
        if (to->queriedType) resolveType(*to->queriedType, scope);
        return;
    }
    if (auto* de = dynamic_cast<const ast::DefaultExpr*>(&e)) {
        if (de->type) resolveType(*de->type, scope);
        return;
    }
    // Recurse into children for everything else.
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (be->left) resolveTypesInExpr(*be->left, scope);
        if (be->right) resolveTypesInExpr(*be->right, scope);
        // fix #5045 (§14.6, v0.307): `other?.Go<...>(p) ?? 0` parses as a
        // BinaryExpr with NullCondCallExpr as the left child. Both children
        // are recursed into above, but neither records a generic-member
        // self-edge — only the CallExpr and NullCondCallExpr arms do that.
        // Record it here so the expanding-instantiation check fires.
        if (be->op == "??") {
            if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(be->left.get()))
                if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                        nc->callee.get()))
                    recordGenericMemberSelfEdge(*ncm, scope);
        }
        return;
    }
    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e)) {
        if (ue->operand) resolveTypesInExpr(*ue->operand, scope);
        return;
    }
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
        if (ma->target) resolveTypesInExpr(*ma->target, scope);
        // per §14.1 (issue #509): resolve any explicit method type args
        // (e.g. `.Identity<int>` → typeArgs[0] resolved to int TypeRef).
        for (const auto& ta : ma->typeArgs) {
            if (ta) resolveType(*ta, scope);
        }
        return;
    }
    if (auto* nc = dynamic_cast<const ast::NullCondMemberExpr*>(&e)) {
        if (nc->target) resolveTypesInExpr(*nc->target, scope);
        // fix #4813 follow-up (§7.5 / §14.5, v0.307): `recv?.Method<T>(...)`
        // carries its explicit method type args exactly as the `.` form
        // does (#1278), so resolve them here too. Unresolved, every
        // `ctx_.resolvedType(ta)` consumer (typeCall's explicit substitution,
        // codegen's explicit binding) saw null: the call counted as having an
        // explicit list but bound nothing, and once #4935 stopped argument
        // inference from backfilling it, `b?.Ret<int>(6)` was typed as the
        // callee's bare `T` (and `b?.Ret<long>(6)` was inferred as `int`).
        for (const auto& ta : nc->typeArgs) {
            if (ta) resolveType(*ta, scope);
        }
        return;
    }
    if (auto* ce = dynamic_cast<const ast::CallExpr*>(&e)) {
        if (ce->callee) resolveTypesInExpr(*ce->callee, scope);
        for (const auto& a : ce->args) {
            if (a.value) resolveTypesInExpr(*a.value, scope);
        }
        // §14.6 (v0.262, #3271): record a generic member's SELF-edge. The
        // callee is inspected AFTER the recursion above, so each spelled type
        // argument already has a resolved TypeRef to record. §14.6 makes each
        // generic member its own node; `instantiations_` carries generic TYPE
        // nodes only, so this is the one place a member self-loop is visible.
        recordGenericMemberSelfEdge(*ce, scope);
        return;
    }
    if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(&e)) {
        if (nc->callee) resolveTypesInExpr(*nc->callee, scope);
        for (const auto& a : nc->args) {
            if (a.value) resolveTypesInExpr(*a.value, scope);
        }
        // fix #5045 (§14.6, v0.307): `other?.Go<...>() ?? 0` has a
        // NullCondCallExpr whose callee is a NullCondMemberExpr. The CallExpr
        // arm above calls recordGenericMemberSelfEdge for calls where callee IS
        // a CallExpr, but a NullCondCallExpr's callee is a NullCondMemberExpr,
        // so it takes the NullCondCallExpr arm and the edge went unrecorded.
        // The callee (NullCondMemberExpr) was already recursed into above, so
        // its type args are resolved when we call the overload here.
        if (auto* ncm =
                dynamic_cast<const ast::NullCondMemberExpr*>(nc->callee.get()))
            recordGenericMemberSelfEdge(*ncm, scope);
        return;
    }
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
        if (ix->target) resolveTypesInExpr(*ix->target, scope);
        for (const auto& a : ix->indices) {
            if (a.value) resolveTypesInExpr(*a.value, scope);
        }
        return;
    }
    if (auto* bg = dynamic_cast<const ast::PostfixBangExpr*>(&e)) {
        if (bg->operand) resolveTypesInExpr(*bg->operand, scope);
        return;
    }
    if (auto* ce = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        if (ce->condition) resolveTypesInExpr(*ce->condition, scope);
        if (ce->thenValue) resolveTypesInExpr(*ce->thenValue, scope);
        if (ce->elseValue) resolveTypesInExpr(*ce->elseValue, scope);
        return;
    }
    if (auto* th = dynamic_cast<const ast::ThrowExpr*>(&e)) {
        if (th->operand) resolveTypesInExpr(*th->operand, scope);
        return;
    }
    if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(&e)) {
        // Lambda parameter types are themselves Types when present.
        for (const auto& p : lam->params) {
            if (p.type) {
                TypeRef* pt = resolveType(*p.type, scope);
                // §28.1 "Type requirement" (v0.193): an `owned` lambda
                // parameter with an EXPLICIT type must carry a class,
                // interface, or bare-type-parameter type. `(owned x: int) =>
                // ...` is rejected. (An UNANNOTATED `owned` lambda parameter
                // has no type of its own here — its admissibility is governed
                // by the target function type's slot, checked at that function
                // type's resolution.)
                if (p.modifier == "owned" || p.modifier == "out owned")
                    checkOwnedDeclType(pt, lam->span.begin,
                                       "a lambda parameter");
            }
        }
        // §27.3 (v0.217, #2101): the optional return-type ascription is a
        // Type too — resolve it so ExprTypecheck can read it via
        // resolvedType() and treat it as the lambda's declared return type.
        if (lam->retType) resolveType(*lam->retType, scope);
        // per §27.3 (v0.388): an `owned` ascription is "under the rules for a
        // method's return type".
        if (lam->retOwned && lam->retType)
            checkOwnedDeclType(ctx_.resolvedType(*lam->retType),
                               lam->span.begin, "a lambda's return type");
        // fix #5111 (§14.6, v0.307): a lambda is ITS OWN function — locals
        // are function-scoped (§21.1), and a lambda body's own locals must
        // not leak into the enclosing method's `currentAnnotatedLocals_`
        // once the lambda ends (over-rejection review found this: a local
        // declared inside a lambda shadowed an outer field of the same name
        // for the rest of the enclosing method's self-edge check, wrongly
        // rejecting a field-receiver call after the lambda as if it were a
        // self-recursive call through the long-gone lambda-local). Save the
        // table before walking the lambda body and restore it after,
        // exactly as currentMethodDecl_/currentOuterType_ are saved/restored
        // around a nested scope elsewhere in this file. The saved copy is
        // NOT cleared first: a lambda body can still self-call through an
        // ENCLOSING local it captures (`v.M<...>()` inside the lambda, `v`
        // declared in the outer method) — the same as any other reference to
        // a captured variable — so the outer table must remain visible
        // while the lambda body is walked, not just after it.
        auto savedAnnotatedLocals = currentAnnotatedLocals_;
        if (lam->exprBody) resolveTypesInExpr(*lam->exprBody, scope);
        for (const auto& s : lam->stmts) {
            if (s) resolveTypesInStmt(*s, scope);
        }
        currentAnnotatedLocals_ = std::move(savedAnnotatedLocals);
        return;
    }
    if (auto* cae = dynamic_cast<const ast::CaseExpr*>(&e)) {
        if (cae->scrutinee) resolveTypesInExpr(*cae->scrutinee, scope);
        for (const auto& arm : cae->arms) {
            // §19: resolve the arm pattern's embedded Type nodes (the `T` in a
            // `var x: T` binding or a `T` type pattern) so ExprTypecheck can
            // type the bound name and codegen can resolve member accesses on it.
            if (arm.pattern) resolveTypesInPattern(*arm.pattern, scope);
            if (arm.guard) resolveTypesInExpr(*arm.guard, scope);
            if (arm.exprBody) resolveTypesInExpr(*arm.exprBody, scope);
            for (const auto& s : arm.stmts) {
                if (s) resolveTypesInStmt(*s, scope);
            }
        }
        return;
    }
    if (auto* we = dynamic_cast<const ast::WithExpr*>(&e)) {
        if (we->source) resolveTypesInExpr(*we->source, scope);
        for (const auto& ia : we->assigns) {
            if (ia.value) resolveTypesInExpr(*ia.value, scope);
        }
        return;
    }
    // §17.15 (v0.216, #2098): the binding atom — each clause's optional
    // ascription is a Type node (`var x: T := E;`, resolved exactly as the
    // §21.1 declaration's), each clause initializer and the body are
    // ordinary expression positions (a `new T(...)` initializer's Type node
    // is resolved by the NewExpr arm above through this recursion).
    if (auto* bx = dynamic_cast<const ast::BindExpr*>(&e)) {
        for (const auto& cl : bx->clauses) {
            if (!cl) continue;
            if (cl->type) resolveType(*cl->type, scope);
            if (cl->initializer) resolveTypesInExpr(*cl->initializer, scope);
        }
        if (bx->body) resolveTypesInExpr(*bx->body, scope);
        return;
    }
    if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(&e)) {
        for (const auto& k : cl->keys) {
            if (k) resolveTypesInExpr(*k, scope);
        }
        for (const auto& v : cl->elements) {
            if (v) resolveTypesInExpr(*v, scope);
        }
        return;
    }
    // §18.5: InterpolatedStringExpr — each expression part may contain type
    // nodes (e.g. `{x is IAnimal}` has a testType; `{new T(...)}`has a new-type).
    // Resolve them so that lowerTypeTest / lowerNew find the resolved TypeRef.
    if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(&e)) {
        for (const auto& part : is->parts) {
            if (part.expr) resolveTypesInExpr(*part.expr, scope);
        }
        return;
    }
    // per §14.1 / §22.12 (issue #520): an IdentifierExpr may carry explicit
    // receiver type arguments (`Registry<int>` in `Registry<int>.Make(...)`).
    // Resolve each type arg so that ctx_.resolvedType() can retrieve them
    // later in ExprTypecheck (the same treatment MemberAccessExpr.typeArgs
    // received for issue #509 at the branch above).
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
        for (const auto& ta : id->typeArgs) {
            if (ta) resolveType(*ta, scope);
        }
        // fix #4582 (§3.6 rule 2, v0.306): the receiver is an INSTANTIATION of
        // that generic type, exactly as a type-position spelling is — record
        // it, or the whole §3.6 rule-2 Pass-2 family is blind at this
        // spelling. Runs after the loop above so every argument already has a
        // resolved TypeRef to record.
        recordStaticReceiverInstantiation(*id, scope);
        // stdlib §4.19 / spec §3.6 rule 2 (#9238): the `FrozenArray<T>`
        // element-type restriction at the FACTORY-CALL position
        // (`FrozenArray<T>.From(…)`). The type argument rides on the
        // identifier's `typeArgs`, so this spelling never reaches
        // `resolveNamed`'s type position.
        checkFrozenArrayFactoryReceiver(*id, scope);
        // fix #7164 (§14.1 / §2.2 / Appendix C.1, v0.343): the §14.1 arity
        // rule at this EXPRESSION position.  The type position enforces it
        // (`resolveNamed`'s "Generic-arity check"); this spelling is not an
        // `ast::Type` node, so it never reached that check and a wrong count
        // was accepted silently.  Runs after the recording above so the two
        // halves see the same site.
        checkExprTypeRefArity(*id, scope);
        return;
    }
    // Literals + ThisBaseTypeOf — no nested Types/Exprs.
    inMemberSignature_ = savedInSig;
}

// fix #4038/#4048/#4050/#4051 (§27.8, v0.294): see the declaration comment
// in TypeResolution.hpp for the full rationale — the ONE shared resolution
// this family of "does this written name denote a type" classification
// predicates needs, reachable from both sema and codegen.
TypeSymbol* resolveAliasToTypeSymbol(SemaContext& ctx, TypeAliasSymbol* aliasSym) {
    if (!aliasSym) return nullptr;
    const auto* aliasDecl = dynamic_cast<const ast::TypeAlias*>(aliasSym->decl);
    if (!aliasDecl || !aliasDecl->aliasedType) return nullptr;
    TypeRef* underlying = ctx.resolvedType(*aliasDecl->aliasedType);
    if (!underlying || underlying->kind != TypeRef::Kind::Named) return nullptr;
    return underlying->declaration;
}

// fix #4554 (§2.7, v0.306): the chain-head warning row. A chain head
// resolves to a TYPE while a same-named accessible member exists on the
// enclosing type — per §2.7 the type wins for chain purposes (the rule-1
// "type outranks member" precedence for chain heads), but the spec asks
// for a declaration-site warning so the programmer can choose to qualify
// `this.` to reach the member. The carve-out: *unless* the member's
// declared type is the resolved type (or an instantiation of the resolved
// generic) — the `property Color: Color` idiom; in that shape the chain
// head and the member refer to the same store and the warning would be
// misleading.
//
// Plus the §2.7 *Consequences* sentence: "a type named `A` in scope
// shadows a module-name prefix `A.…` for chain purposes (the compiler
// warns when both readings exist — qualify via an alias to reach the
// module)". This is the second half of the same warning family: a chain
// head resolving to a local type while an imported module with the same
// name is also in scope (rule 2's prefix would have matched). The local
// type wins per §2.2 — locals beat imports — but the spec asks for the
// warning so the module remains reachable via an explicit alias.
//
// Called from ExprTypecheck_Exprs.cpp's IdentifierExpr handler right
// after the chain-head lookup resolves to a type. `shadowedEnclosingMember`
// is the same-named member in the enclosing type (nullable — null when
// the chain head's enclosing type has no such member); the warning row
// is suppressed when its declared type matches the resolved type. Both
// halves are independent — a case may fire only one, both, or neither.
void warnChainHeadTypeShadows(
    SemaContext& ctx,
    std::string_view headName,
    const TypeSymbol* resolvedType,
    const std::unordered_set<std::string>& sourceImports,
    const Symbol* shadowedEnclosingMember,
    SourceLocation loc) {
    // (A) §2.7 warning row: chain head resolves to a type while a
    // same-named accessible member exists. Carve-out: the member's
    // declared type must NOT be the resolved type — the `property
    // Color: Color` idiom is exactly the case where it IS, and the
    // warning would falsely advise `this.` qualification for what is
    // already the same store.
    //
    // fix #7085: the half is now `warnChainHeadMemberShadowedByType`, the
    // ONE text for the rule — the TYPE path (`resolveNamed`, this file)
    // calls the same helper, so the two positions cannot drift apart.
    warnChainHeadMemberShadowedByType(ctx, headName, resolvedType,
                                       shadowedEnclosingMember, loc,
                                       ChainHeadWarningPosition::Value);

    // (B) §2.7 consequence: a type named `A` in scope shadows an imported
    // module-name prefix `A.…` — warn when both readings exist. The local
    // type wins per §2.2 (locals beat imports), but the spec asks for the
    // warning so the module remains reachable via an explicit alias.
    if (!sourceImports.empty() &&
        sourceImports.count(std::string(headName))) {
        ctx.diagnostics().report(
            Severity::Warning, loc,
            std::string("warning: chain head `") + std::string(headName) +
                "` resolves to the local type, which shadows the imported "
                "module-name prefix `" + std::string(headName) +
                ".\xE2\x80\xA6` — qualify via an alias to reach the "
                "module (\xC2\xA7""2.7)");
    }
}

// §15.1.1 / §3.6 rule 2 (fix #4678) — Pass 2 for the owning-inline-array
// element check, the `[N owned]T` sibling of checkOwningElementInstantiations
// (TypeResolution_Checks.cpp, #2713).
//
// §15.1.1, v0.307: "The form `[N owned]T` ... denotes an inline array whose
// slots own their (non-null) class-typed contents. T must be a class or
// interface type; value types and runtime-managed reference types are not
// admitted with the `owned` marker. When T is a generic type parameter, the
// class-or-interface restriction is checked at instantiation ... paralleling
// the generic-class-fields rule of §28.5." Per #4367's ruling (v0.300), a
// field-type mention forms the constructed type and is itself an
// instantiation site — `new` is not required.
//
// The declaration-site check (resolveType's InlineArray arm above) admits
// `[N owned]T` inside `class Pool<T>` because T is a placeholder there.
// Without this pass nothing ever re-checked the binding, so `Pool<string>`
// was admitted with no diagnostic at any severity (rule-corpus case
// s15_1_1_0003).
//
// Modelled on checkOwningElementInstantiations's shape (including its
// chained-binding worklist for `class Outer<U>` holding `Inner<U>` whose body
// is the one with the owning inline array) — see that function's own comment
// for the full rationale; the only difference here is the site's shape
// (InlineArray, no container name to key or spell a diagnostic around) and
// the diagnostic wording, which names `[N owned]T` instead of a container.
void Resolver::checkOwningInlineArrayElementInstantiations() {
    // One diagnostic per (instantiation site, parameter) — mirrors
    // checkOwningElementInstantiations's key, minus `container` (there is
    // only one shape here, so the parameter alone disambiguates a body that
    // misuses two different parameters).
    std::set<std::pair<const void*, std::string_view>> reported;
    for (const OwningInlineArrayElementSite& s : owningInlineArrayElementSites_) {
        if (!s.enclosingType) continue;
        std::size_t paramIdx = s.enclosingType->genericParams.size();
        for (std::size_t i = 0; i < s.enclosingType->genericParams.size(); ++i) {
            if (s.enclosingType->genericParams[i] &&
                s.enclosingType->genericParams[i]->name == s.paramName) {
                paramIdx = i;
                break;
            }
        }
        // Not a type parameter of the enclosing TYPE — e.g. a generic
        // METHOD's own parameter, whose bindings are not recorded in
        // instantiations_. Nothing to re-check (the recorder's own
        // nameBoundByCurrentMethod guard should already have excluded a
        // shadowing case, but a NON-shadowing method parameter of the same
        // name is not distinguishable there — same residual as #2736(a)).
        if (paramIdx >= s.enclosingType->genericParams.size()) continue;

        struct Pending {
            TypeSymbol* type;
            std::string_view paramName;
            std::size_t idx;
        };
        std::vector<Pending> work{{s.enclosingType, s.paramName, paramIdx}};
        std::set<std::pair<TypeSymbol*, std::string_view>> seen;
        while (!work.empty()) {
            Pending p = work.back();
            work.pop_back();
            if (!seen.insert({p.type, p.paramName}).second) continue;
            for (const GenericInstantiation& inst : instantiations_) {
                if (inst.type != p.type) continue;
                if (p.idx >= inst.argRefs.size()) continue;
                const TypeRef* arg = inst.argRefs[p.idx];
                const ast::Type* argAst = (p.idx < inst.argAsts.size())
                                              ? inst.argAsts[p.idx] : nullptr;
                if (!arg || arg->kind == TypeRef::Kind::Error) continue;

                if (isBareGenericParamBinding(arg, argAst)) {
                    if (!inst.enclosingType) continue;
                    std::string_view nextName = argAst->name->parts.front();
                    bool boundByMethod = false;
                    if (inst.methodGenericParams) {
                        for (const ast::GenericParam& gp :
                             *inst.methodGenericParams) {
                            if (gp.name == nextName) {
                                boundByMethod = true;
                                break;
                            }
                        }
                    }
                    if (boundByMethod) continue;
                    std::size_t nextIdx = inst.enclosingType->genericParams.size();
                    for (std::size_t i = 0;
                         i < inst.enclosingType->genericParams.size(); ++i) {
                        if (inst.enclosingType->genericParams[i] &&
                            inst.enclosingType->genericParams[i]->name ==
                                nextName) {
                            nextIdx = i;
                            break;
                        }
                    }
                    if (nextIdx >= inst.enclosingType->genericParams.size())
                        continue;
                    work.push_back({inst.enclosingType, nextName, nextIdx});
                    continue;
                }

                std::string badDesc = owningElementBadDesc(arg);
                if (badDesc.empty()) continue;
                if (!reported.insert({inst.siteKey, s.paramName}).second)
                    continue;
                // Names the type that DECLARES the `[N owned]T` field
                // (s.enclosingType) and its parameter, not p.type — through a
                // chain those differ, and it is the declaring site the
                // reader must go fix. The location is the instantiation that
                // made the binding concrete, per §3.6 rule 2.
                ctx_.diagnostics().report(
                    Severity::Error, inst.loc,
                    std::string("`[N owned]T` requires T to be a class or "
                                "interface type (\xC2\xA7""15.1.1) "
                                "\xE2\x80\x94 at this instantiation, `") +
                    std::string(s.enclosingType->name) +
                    "`'s type parameter `" + std::string(s.paramName) +
                    "`, used as an owning inline array's element type, is "
                    "bound to " + badDesc +
                    ", which has no disposal obligation and cannot be owned "
                    "by an inline array's slots (\xC2\xA7""3.6 rule 2 "
                    "\xE2\x80\x94 the property is evaluated at each "
                    "instantiation).");
            }
        }
    }
}

}  // namespace bezel::sema
