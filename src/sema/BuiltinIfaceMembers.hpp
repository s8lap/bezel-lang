#pragma once

// The DECLARATION-LESS built-in interfaces' DECLARED MEMBERS — the standard
// library's own declarations, transcribed ONCE, and read by BOTH walks that
// ask the question "what members must a type that lists this head declare?".
//
// fix #10718 (spec §12.5 / §14.2 rule 1 / §11.2, stdlib §2.10 / §2.14 /
// §2.15 / §2.18 / §4.1 / §4.2 / §4.12 / §4.13 / §5 / §6.5, v0.363): the
// tables used to live in sema/TypeResolution_Checks.cpp, where only the §14.2
// BOUND walk could read them — so §12.5's completeness set, which asks the
// same question at the DECLARATION, had no member list to read, and collected
// NO obligation for a built-in head outside the enumeration and collection
// families (whose members the §12.5 site spelled out AGAIN, by hand, in
// `builtinInterfaceAbstractSurface`). Two tables for one standard library is
// the shape the house's own rules forbid ("a hand-maintained SECOND mirror of
// the standard library is not acceptable" — the ruling behind
// `scripts/check_builtin_declared_params.py`), so the ONE table moves HERE,
// and §12.5 reads it.
//
// The house's precedent for a shared built-in table is
// sema/BuiltinInterfaceAncestors.hpp (the built-in collection-to-interface
// relation), which the same reasoning produced.
//
// WHAT THE TABLES HOLD. `builtinInterfaceExtensionEdges()` is the standard
// library's own declaration of what each built-in interface EXTENDS (stdlib
// §4.1 / §4.2 / §4.12 / §4.13 / §5), and `kBuiltinIfaceMembers` is the
// standard library's own declaration of the MEMBERS each built-in interface
// declares. Every row is transcribed from the standard library document's own
// listing; nothing here is inferred, and the §-citation on each row is the
// section that declares it.

#include <array>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "common/BuiltinDeclaredBases.hpp"  // the standard library's declared bases
#include "common/BuiltinRegistry.hpp"  // builtinDisposalFamilyParent — the §2.10 disposal edges
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// fix #10467 / #10466 (spec §14.2 *Interface conformance* rules 1-4 and 7,
// stdlib §4.1 / §4.2 / §4.12 / §5 / §2.10, v0.361): the BUILT-IN INTERFACE
// EXTENSION EDGES — the STANDARD LIBRARY's own declarations of what each
// built-in interface extends.
//
// §14.2 rule 1 admits a class that "lists I (or any interface extending I) in
// its inheritance clause"; rule 2 says the same of a record and rule 3 of an
// interface. So a candidate that lists `IList<int>` conforms to
// `IEnumerable<int>` — `IList<T>` extends `IReadOnlyList<T>` and
// `ICollection<T>`, which extend `IReadOnlyCollection<T>`, which extends
// `IEnumerable<T>` (stdlib §4.1 and §4.12) — and a candidate that lists
// `IAsyncDisposable` conforms to `IDisposable` (stdlib §2.10).
//
// THE `IDisposable` HALF IS NOT SPELLED HERE. `common::kBuiltinDisposalFamilyHeads`
// (src/common/BuiltinRegistry.cpp) already tabulates it — the family of the
// built-in interfaces that extend `IDisposable` directly or transitively
// (stdlib §2.10) — and `common::builtinDisposalFamilyParent` is read by the
// closure below, so the disposal edges are stated ONCE. This table holds the
// edges that table does not.
//
// THE EDGES, AS THE STANDARD LIBRARY DECLARES THEM (v0.361):
//
//   interface                     extends                      stdlib
//   ----------------------------- ---------------------------- --------
//   IReadOnlyCollection<out T>    IEnumerable<T>               §4.1
//   IReadOnlyList<out T>          IReadOnlyCollection<T>       §4.1
//   ICollection<T>                IReadOnlyCollection<T>       §4.1
//   IList<T>                      IReadOnlyList<T>             §4.1
//   IList<T>                      ICollection<T>               §4.1
//   IOwningCollection<T>          IReadOnlyCollection<T>       §4.2
//   IOwningList<T>                IReadOnlyList<T>             §4.2
//   IOwningList<T>                IOwningCollection<T>         §4.2
//   IGrouping<TKey, T>            IEnumerable<T>               §5
//   IOrderedEnumerable<T>          IEnumerable<T>               §5
//
// (`IEnumerable<out T>` is the root of the iteration family — stdlib §4.12 —
// and `IEnumerator<out T>` extends `IDisposable` (stdlib §4.12), which is the
// disposal table's edge.)
//
// fix #10532 (spec §14.2 *Interface conformance* rules 1-4 and 7, §14.1
// *Instantiation and its site*, stdlib §4.1 / §4.2 / §4.12 / §5, v0.361): the
// edge also carries the TYPE ARGUMENT it passes up — the ANCESTOR's
// instantiation is the one the extension edge carries, and it is not always
// the descendant's FIRST argument.
//
// §14.1 (*Instantiation and its site*): "An instantiation of a generic
// declaration is the constructed type ... obtained by SUBSTITUTING type
// arguments for its type parameters", so `IList<int>` extends
// `IEnumerable<int>` — the element type rides the edge — and NOT
// `IEnumerable<char>`. Every collection edge passes its FIRST argument up;
// `IGrouping<TKey, T>` extends `IEnumerable<T>` (stdlib §5), so THAT edge
// passes its SECOND argument up, and the two are told apart here.
struct BuiltinInterfaceEdge {
    std::string_view head;    // the built-in interface that extends
    std::string_view parent;  // the built-in interface it extends
    std::size_t parentArity;  // the parent's type-argument count
    std::size_t argIndex;     // which of the head's arguments fills it
};
// The edges are not written here: they are read from the one table of the
// standard library's declarations (common/BuiltinDeclaredBases.hpp, which
// scripts/check_builtin_declared_bases.py keeps true to the document). An
// edge is a base of an interface row of the form `Parent<$i>`; a base
// without type arguments is `IDisposable` or `IAsyncDisposable`, the disposal
// table's edge, as above.
inline const std::vector<BuiltinInterfaceEdge>& builtinInterfaceExtensionEdges() {
    static const std::vector<BuiltinInterfaceEdge> edges = [] {
        std::vector<BuiltinInterfaceEdge> out;
        for (const auto& row : common::kBuiltinDeclaredTypes) {
            if (row.kind != common::BuiltinTypeKind::Interface) continue;
            std::string_view rest = row.bases;
            while (!rest.empty()) {
                // One base: up to the next comma outside `<...>`.
                std::size_t end = 0, depth = 0;
                for (; end < rest.size(); ++end) {
                    if (rest[end] == '<') ++depth;
                    else if (rest[end] == '>') --depth;
                    else if (rest[end] == ',' && depth == 0) break;
                }
                const std::string_view base = rest.substr(0, end);
                rest.remove_prefix(end < rest.size() ? end + 1 : end);
                const std::size_t open = base.find("<$");
                if (open == std::string_view::npos || base.back() != '>') continue;
                std::size_t index = 0;
                bool digits = open + 2 < base.size() - 1;
                for (std::size_t i = open + 2; i + 1 < base.size(); ++i) {
                    if (base[i] < '0' || base[i] > '9') { digits = false; break; }
                    index = index * 10 + static_cast<std::size_t>(base[i] - '0');
                }
                if (digits) out.push_back({row.head, base.substr(0, open), 1, index});
            }
        }
        return out;
    }();
    return edges;
}

// fix #10533 (spec §14.2 *Interface conformance* rule 2, stdlib §2.10 / §2.14
// / §2.15 / §2.18 / §4.1 / §4.2 / §4.12 / §4.13 / §5 / §6.5, v0.361): the
// members each DECLARATION-LESS built-in interface DECLARES — the half of
// §14.2 rule 2 that says "and DECLARES MATCHING MEMBERS".
//
// The built-in interfaces carry NO synthesized declaration, so the §14.2 walk
// has no interface list to read and no member list either; this table IS that
// list, read from the standard library's own declarations (the §-citation is
// the section that declares the member).
//
// The member is matched by NAME and by PARAMETER COUNT, and an INDEXER is
// matched by being an indexer (the symbol's own name for an indexer is the
// house-wide ".this" — src/sema/SymbolCollection.cpp).
//
// THE TWO CAPABILITY HEADS ARE NOT HERE. `ISerializable` and `IDeserializable`
// are answered by their OWN arm of the shared predicate (fix #10531), where the
// standard library SYNTHESIZES the member for a type that DECLARES the
// conformance (spec §9.8: "synthesis for a type that declares conformance") —
// so no member is required of the conforming type there.
struct BuiltinIfaceMember {
    std::string_view iface;    // the built-in interface that DECLARES the member
    std::string_view member;   // the member's name (".this" for an INDEXER)
    std::size_t arity;         // the member's parameter count
    bool isProperty;           // a PROPERTY (an indexer is a property too)
    // fix #10746 (spec §11.2, §14.2 rule 2, v0.361): the member's DECLARED
    // SIGNATURE — the parameter types and the return type, spelled in the
    // house's mini-notation (see `BuiltinIfaceType` below).
    //
    // An EMPTY spelling is NO TYPE OPINION: the comparison is SKIPPED for
    // that position, so a position with no type opinion costs a rejection
    // that does not fire, never a false one — the same direction the built-in
    // PARAMETER table takes (src/common/BuiltinRegistry.cpp's
    // `kBuiltinParams`: a row with no type opinion costs a rejection that
    // does not fire, never a false one).
    std::string_view paramTypes = "";
    std::string_view returnType = "";
    // fix #10718 (spec §23.4 / stdlib §4.1 / §4.2, v0.363): an INDEXER's
    // ACCESSOR SHAPE — READ-WRITE (`property [i: int]: T;`) or READ-ONLY
    // (`readonly property [i: int]: T;`).
    //
    // The standard library declares the two shapes differently, and the
    // difference is a DIFFERENCE OF OBLIGATION: §23.4's accessor rule makes a
    // read-write indexer require a SETTER, so a class that lists `IList<T>`
    // owes a setter and a class that lists `IReadOnlyList<T>` does not. The
    // flag is false for every non-indexer member, and true only for the two
    // read-write rows (`IList<T>` and `IOwningList<T>` — stdlib §4.1 / §4.2).
    bool readWriteIndexer = false;
    // fix #10792 (spec §22.15 rule 1 "Checking and dispatch", stdlib §4.1,
    // v0.363): whether the member is DECLARED `pure` — the standard
    // library's own spelling of the member, read here for the same reason
    // the table exists at all ("the standard library's own declaration of the
    // MEMBERS each built-in interface declares").
    //
    // §22.15 rule 1: "a class member implementing a pure interface member
    // must be declared `pure`; omission is a compile error at the …
    // implementation" — so a head that declares a `pure` member carries an
    // OBLIGATION the conforming class must discharge, exactly as a user
    // interface's `pure` member does.
    //
    // Exactly ONE stdlib interface member is `pure`-declared, on
    // `IReadOnlyCollection<T>` — the standard library's own listing
    // (stdlib §4.1) is `pure readonly property Count: int;`. Every other
    // row is false — the collection
    // INDEXERS are declared WITHOUT `pure` (stdlib §4.1 / §4.2 — §22.15's
    // own body-rules text says so: "`IReadOnlyList<T>`'s indexer is not
    // `pure`-declared"), and `IEnumerator<T>.Current` likewise.
    bool isPure = false;
    // Every class that lists the interface answers this member from a table in
    // its itmap (codegen/BuiltinFaceDispatch.hpp). Only such a member can be
    // called where the static type names no method: on a type parameter bounded
    // by the interface (§14.2) and on an interface that extends it (§11.2,
    // v0.376).
    bool inItmap = false;
};
constexpr std::array<BuiltinIfaceMember, 63> kBuiltinIfaceMembers = {{
    // §2.10 — the disposal family. `Dispose` is the class's IMPLICIT member
    // (§28.2: "every class conforms to `IDisposable` without listing it"), so
    // the reader exempts it for a class.
    {"IDisposable", "Dispose", 0, false, "", "unit"},
    // Not `inItmap`: a direct `DisposeAsync()` call must also run the cascade
    // and free the object (§37.9 step 2), which no lowering does yet (#7389).
    {"IAsyncDisposable", "DisposeAsync", 0, false, "", "Task"},
    // §2.14 / §2.15 — the serialization vocabulary. `ISerializable` declares
    // `Serialize(s: ISerializer)`; `IDeserializable` declares NO member (its
    // reconstruction entry point is a static factory, recognized by name —
    // stdlib §2.15).
    {"ISerializer", "WriteInt", 1, false},
    {"ISerializer", "WriteUInt", 1, false},
    {"ISerializer", "WriteFloat", 1, false},
    {"ISerializer", "WriteDecimal", 1, false},
    {"ISerializer", "WriteBool", 1, false},
    {"ISerializer", "WriteString", 1, false},
    {"ISerializer", "WriteChar", 1, false},
    {"ISerializer", "WriteNull", 0, false},
    {"ISerializer", "BeginObject", 1, false},
    {"ISerializer", "WriteFieldName", 1, false},
    {"ISerializer", "EndObject", 0, false},
    {"ISerializer", "BeginArray", 1, false},
    {"ISerializer", "EndArray", 0, false},
    {"IDeserializer", "ReadInt", 0, false},
    {"IDeserializer", "ReadUInt", 0, false},
    {"IDeserializer", "ReadFloat", 0, false},
    {"IDeserializer", "ReadDecimal", 0, false},
    {"IDeserializer", "ReadBool", 0, false},
    {"IDeserializer", "ReadString", 0, false},
    {"IDeserializer", "ReadChar", 0, false},
    {"IDeserializer", "TryReadNull", 0, false},
    {"IDeserializer", "BeginObject", 0, false},
    {"IDeserializer", "ReadFieldName", 0, false},
    {"IDeserializer", "SkipValue", 0, false},
    {"IDeserializer", "EndObject", 0, false},
    {"IDeserializer", "BeginArray", 0, false},
    {"IDeserializer", "HasMoreElements", 0, false},
    {"IDeserializer", "EndArray", 0, false},
    // §2.18 — the formattability face. `ToString(format: string): string` is
    // NOT one of `Object`'s virtual-member spellings (§8.1's `ToString()`), so
    // it is a member the conforming type must DECLARE.
    {"IFormattable", "ToString", 1, false, "string", "string"},
    // §4.12 — the borrowing enumeration interfaces.
    {"IEnumerable", "GetEnumerator", 0, false, "", "IEnumerator<T0>"},
    {"IEnumerator", "Current", 0, true, "", "T0"},
    {"IEnumerator", "MoveNext", 0, false, "", "bool"},
    {"IAsyncEnumerable", "GetAsyncEnumerator", 1, false, "CancellationToken", "IAsyncEnumerator<T0>"},
    {"IAsyncEnumerator", "Current", 0, true, "", "T0"},
    {"IAsyncEnumerator", "MoveNextAsync", 0, false, "", "Task<bool>"},
    // §4.13 — the owning enumeration interfaces.
    {"IOwningEnumerable", "GetOwningEnumerator", 0, false, "", "IOwningEnumerator<T0>"},
    {"IOwningEnumerator", "TakeCurrent", 0, false, "", "T0"},
    {"IOwningEnumerator", "MoveNext", 0, false, "", "bool"},
    {"IOwningAsyncEnumerable", "GetOwningAsyncEnumerator", 1, false, "CancellationToken", "IOwningAsyncEnumerator<T0>"},
    {"IOwningAsyncEnumerator", "TakeCurrent", 0, false, "", "T0"},
    {"IOwningAsyncEnumerator", "MoveNextAsync", 0, false, "", "Task<bool>"},
    // §4.1 / §4.2 — the borrowing and owning collection families.
    // fix #10792 (§22.15 rule 1, stdlib §4.1, v0.363): `IReadOnlyCollection`
    // declares its `Count` PURE (`pure readonly property Count: int;` — the
    // standard library's own listing), so a class that lists the head owes a
    // pure `Count` (§22.15 rule 1: "a class member implementing a pure
    // interface member must be declared `pure`"). The `IReadOnlyList` /
    // `IList` indexers are declared WITHOUT `pure` (stdlib §4.1 / §4.2), so
    // their rows carry no purity.
    {"IReadOnlyCollection", "Count", 0, true, "", "int", false, true},
    {"IReadOnlyList", ".this", 1, true, "int", "T0"},
    {"ICollection", "IsReadOnly", 0, true, "", "bool"},
    {"ICollection", "Add", 1, false, "T0", "unit"},
    {"ICollection", "Clear", 0, false, "", "unit"},
    {"ICollection", "Contains", 1, false, "T0", "bool"},
    {"ICollection", "Remove", 1, false, "T0", "bool"},
    {"IList", ".this", 1, true, "int", "T0", true},
    {"IList", "Insert", 2, false, "int,T0", "unit"},
    {"IOwningCollection", "IsReadOnly", 0, true, "", "bool"},
    {"IOwningCollection", "Add", 1, false, "T0", "unit"},
    {"IOwningCollection", "Clear", 0, false, "", "unit"},
    {"IOwningCollection", "Contains", 1, false, "T0", "bool"},
    {"IOwningCollection", "Remove", 1, false, "T0", "bool"},
    {"IOwningList", ".this", 1, true, "int", "T0", true},
    {"IOwningList", "Insert", 2, false, "int,T0", "unit"},
    // §5 — the LINQ grouping and ordering interfaces.
    {"IGrouping", "Key", 0, true, "", "T0"},
    // §6.5 — the event faces. `(T0)->unit` spells the handler `(T) -> ()`.
    {"IEvent", "Subscribe", 1, false, "(T0)->unit", "Subscription", false, false, /*inItmap=*/true},
    {"IAsyncEvent", "Subscribe", 1, false, "(T0)->Task", "Subscription", false, false, /*inItmap=*/true},
    {"ISharedEvent", "Subscribe", 1, false, "(T0)->unit", "Subscription", false, false, /*inItmap=*/true},
}};

// fix #10533 (spec §14.2 *Interface conformance* rule 2, stdlib §2.10 /
// §4.1 / §4.12 / §5, v0.361): the members a built-in interface DECLARES — its
// own members plus those of its built-in ANCESTORS (the same closure the
// conformance walk reads over the standard library's extension edges).
// fix #10746 (spec §11.2, §14.2 rule 2, v0.361): a collected member TOGETHER
// with the SUBSTITUTION of the interface that declares it — the head's own
// type arguments, in the order the head declares them.
//
// §11.2's matching rule reads the parameter and return types "under the
// interface's substitution" (§14.1: "An instantiation of a generic declaration
// is the constructed type ... obtained by SUBSTITUTING type arguments for its
// type parameters"), so the comparison needs the substitution and the member
// alone does not carry it.
struct CollectedBuiltinIfaceMember {
    const BuiltinIfaceMember* member = nullptr;
    std::vector<TypeRef*> subst;
};

inline void collectBuiltinIfaceMembers(
    std::string_view iface, const std::vector<TypeRef*>& args,
    std::vector<CollectedBuiltinIfaceMember>& out) {
    if (iface.empty()) return;
    // The walk's own node carries the head's ARGUMENTS: the head's own for the
    // root, and — over an extension edge — the argument the edge passes up
    // (`builtinInterfaceExtensionEdges()`'s own `argIndex`: every collection
    // edge passes its FIRST argument up, and `IGrouping<TKey, T>`'s edge
    // passes its SECOND — stdlib §5).
    struct Node {
        std::string_view head;
        std::vector<TypeRef*> args;
    };
    std::vector<Node> frontier;
    frontier.push_back(Node{iface, args});
    std::unordered_set<std::string_view> seen{iface};
    for (std::size_t i = 0; i < frontier.size(); ++i) {
        const Node node = frontier[i];  // a copy: `frontier` may reallocate
        for (const auto& m : kBuiltinIfaceMembers)
            if (m.iface == node.head)
                out.push_back(CollectedBuiltinIfaceMember{&m, node.args});
        for (const auto& e : builtinInterfaceExtensionEdges()) {
            if (e.head != node.head) continue;
            if (!seen.insert(e.parent).second) continue;
            std::vector<TypeRef*> parentArgs(e.parentArity, nullptr);
            if (e.argIndex < node.args.size()) parentArgs[0] = node.args[e.argIndex];
            frontier.push_back(Node{e.parent, parentArgs});
        }
        const std::string_view dp = common::builtinDisposalFamilyParent(node.head);
        if (!dp.empty() && seen.insert(dp).second) frontier.push_back(Node{dp, {}});
    }
}

}  // namespace bezel::sema
