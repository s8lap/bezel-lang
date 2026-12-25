#pragma once

// The bases every standard-library class and interface DECLARES: the built-in
// half of the declared-supertype relation (sema/DeclaredSupertypes.hpp).
//
// Spec §5.1 *Reference conversions* (v0.370) converts a class "to base class,
// transitively", a type "to an interface it implements or conforms to" and an
// interface "to extended interface, directly or transitively"; §14.2
// *Interface conformance* rule 1 reads a class's inheritance clause, rule 3 an
// interface's extension chain, and adds that "`IDisposable` is the only
// interface a class conforms to unlisted ... `Object` and the standard
// library's own classes included". A built-in type has no declaration the
// compiler can read, so this table IS its inheritance clause.
//
// One row per class and interface that docs/Bezel_Standard_Library.md
// declares, and per record named below, in the document's order: the head,
// its type-parameter count, its kind, the base list as the document writes it (type parameters as $0, $1, ...; no
// spaces), and the section that declares it. scripts/
// check_builtin_declared_bases.py compares every row with the document and
// fails on a row the document does not have, on a declaration without a row
// and on a reserved head (BuiltinRegistry.cpp) without a row.
//
// A head with a row is COMPLETE: the relation may conclude "no conversion"
// from it. A head without a row is outside the relation, and the relation
// answers "unknown" for it. The rows that are not declarations: `Task<T>` and
// `OwningTask<T>`, whose base the document states in a sentence (stdlib §6.7:
// "The parameter type `Task` accepts any subtype: `Task`, `Task<T>`, and
// `OwningTask<T>`"); the checker searches the document for that sentence.
//
// Not here, and why:
//   * the generated `IDisposable` of a class (§37.1): the relation adds it;
//   * the built-in exception parents: common::builtinExceptionParentOf
//     (BuiltinRegistry.cpp) is their one statement, and the relation reads it.
//     A row of an exception class repeats the document's clause, and the
//     checker compares its class base with that table;
//   * the records, except `Range<T>` and `DictionaryEntry<K, V>`, and
//     `String`. A record converts to the interfaces it lists and to nothing
//     else (§5.1, §9.6), so those two have a row. The spans convert between
//     each other by rules of their own (stdlib §4.14, §4.15), and the records
//     without type arguments and the primitive are answered by
//     stdlibValueBuiltinConformsToBuiltinIface and
//     primitiveConformsToStdlibIface (§14.2 rules 2 and 5). A type without a
//     row is outside the relation.
// per §5.1, §14.2, §37.1, stdlib §2 to §10

#include <array>
#include <cstddef>
#include <string_view>

namespace bezel::common {

enum class BuiltinTypeKind { Class, Interface, Record };

struct BuiltinDeclaredType {
    std::string_view head;     // the type's own name
    std::size_t arity;         // its type-parameter count
    BuiltinTypeKind kind;
    std::string_view bases;    // "IList<$0>,ICollection<$0>"; empty: none
    std::string_view section;  // the stdlib section of the declaration
};

namespace declared_bases_detail {
using K = BuiltinTypeKind;

inline constexpr std::array<BuiltinDeclaredType, 124> kBuiltinDeclaredTypes = {{
    {"Console", 0, K::Class, "", "2.1"},
    {"Math", 0, K::Class, "", "2.2"},
    {"Convert", 0, K::Class, "", "2.3"},
    {"Environment", 0, K::Class, "", "2.4"},
    {"ArgumentOutOfRangeException", 0, K::Class, "ArgumentException", "2.5"},
    {"Random", 0, K::Class, "", "2.7"},
    {"IComparable", 1, K::Interface, "", "2.8"},
    {"IEquatable", 1, K::Interface, "", "2.9"},
    {"IDisposable", 0, K::Interface, "", "2.10"},
    {"IAsyncDisposable", 0, K::Interface, "IDisposable", "2.10"},
    {"Subscription", 0, K::Class, "", "2.11"},
    {"BitConverter", 0, K::Class, "", "2.12"},
    {"Type", 0, K::Class, "", "2.13"},
    {"ISerializer", 0, K::Interface, "", "2.14"},
    {"IDeserializer", 0, K::Interface, "", "2.14"},
    {"ISerializable", 0, K::Interface, "", "2.14"},
    {"IDeserializable", 0, K::Interface, "", "2.14"},
    {"JsonSerializer", 0, K::Class, "ISerializer", "2.15"},
    {"JsonDeserializer", 0, K::Class, "IDeserializer", "2.15"},
    {"BinarySerializer", 0, K::Class, "ISerializer", "2.15"},
    {"BinaryDeserializer", 0, K::Class, "IDeserializer", "2.15"},
    {"Json", 0, K::Class, "", "2.15"},
    {"Binary", 0, K::Class, "", "2.15"},
    {"SerializationException", 0, K::Class, "Exception", "2.15"},
    {"Shared", 1, K::Class, "IDisposable", "2.16"},
    {"Weak", 1, K::Class, "IDisposable", "2.16"},
    {"TypeInitializationException", 0, K::Class, "Exception", "2.17"},
    {"IFormattable", 0, K::Interface, "", "2.18"},
    {"INumber", 1, K::Interface, "", "2.19"},
    {"ISteppable", 1, K::Interface, "", "2.19"},
    {"IParsable", 1, K::Interface, "", "2.19"},
    {"ICollectionLiteralTarget", 2, K::Interface, "", "2.19"},
    {"IOwningCollectionLiteralTarget", 2, K::Interface, "", "2.19"},
    {"ScopeGuard", 0, K::Class, "", "2.21"},
    {"StringBuilder", 0, K::Class, "", "3.1"},
    {"Encoding", 0, K::Class, "", "3.2"},
    {"IReadOnlyCollection", 1, K::Interface, "IEnumerable<$0>", "4.1"},
    {"IReadOnlyList", 1, K::Interface, "IReadOnlyCollection<$0>", "4.1"},
    {"ICollection", 1, K::Interface, "IReadOnlyCollection<$0>", "4.1"},
    {"IList", 1, K::Interface, "IReadOnlyList<$0>,ICollection<$0>", "4.1"},
    {"IOwningCollection", 1, K::Interface, "IReadOnlyCollection<$0>,IDisposable", "4.2"},
    {"IOwningList", 1, K::Interface, "IReadOnlyList<$0>,IOwningCollection<$0>", "4.2"},
    {"Array", 1, K::Class, "IList<$0>,ICollectionLiteralTarget<Array<$0>,$0>", "4.4"},
    {"OwningArray", 1, K::Class, "IOwningList<$0>,IOwningEnumerable<$0>,IOwningCollectionLiteralTarget<OwningArray<$0>,$0>", "4.5"},
    {"LinkedList", 1, K::Class, "ICollection<$0>,ICollectionLiteralTarget<LinkedList<$0>,$0>", "4.6"},
    {"LinkedListNode", 1, K::Class, "", "4.6"},
    {"OwningLinkedList", 1, K::Class, "IOwningCollection<$0>,IOwningCollectionLiteralTarget<OwningLinkedList<$0>,$0>", "4.7"},
    {"Dictionary", 2, K::Class, "ICollection<DictionaryEntry<$0,$1>>", "4.8"},
    {"DictionaryEntry", 2, K::Record, "", "4.8"},
    {"IEqualityComparer", 1, K::Interface, "", "4.8"},
    {"KeyNotFoundException", 0, K::Class, "Exception", "4.8"},
    {"OwningDictionary", 2, K::Class, "IDisposable", "4.9"},
    {"DrainedEntry", 2, K::Class, "IDisposable", "4.9"},
    {"Set", 1, K::Class, "ICollection<$0>,ICollectionLiteralTarget<Set<$0>,$0>", "4.10"},
    {"OwningSet", 1, K::Class, "IOwningCollection<$0>,IOwningCollectionLiteralTarget<OwningSet<$0>,$0>", "4.10"},
    {"Stack", 1, K::Class, "IReadOnlyCollection<$0>,ICollectionLiteralTarget<Stack<$0>,$0>", "4.11"},
    {"OwningStack", 1, K::Class, "IReadOnlyCollection<$0>,IOwningCollectionLiteralTarget<OwningStack<$0>,$0>", "4.11"},
    {"Queue", 1, K::Class, "IReadOnlyCollection<$0>,ICollectionLiteralTarget<Queue<$0>,$0>", "4.11"},
    {"OwningQueue", 1, K::Class, "IReadOnlyCollection<$0>,IOwningCollectionLiteralTarget<OwningQueue<$0>,$0>", "4.11"},
    {"IEnumerable", 1, K::Interface, "", "4.12"},
    {"IEnumerator", 1, K::Interface, "IDisposable", "4.12"},
    {"IAsyncEnumerable", 1, K::Interface, "", "4.12"},
    {"IAsyncEnumerator", 1, K::Interface, "IAsyncDisposable", "4.12"},
    {"IOwningEnumerable", 1, K::Interface, "IDisposable", "4.13"},
    {"IOwningEnumerator", 1, K::Interface, "IDisposable", "4.13"},
    {"IOwningAsyncEnumerable", 1, K::Interface, "IAsyncDisposable", "4.13"},
    {"IOwningAsyncEnumerator", 1, K::Interface, "IAsyncDisposable", "4.13"},
    {"OwningBuffer", 1, K::Class, "IEnumerable<$0?>", "4.14"},
    {"FrameBuffer", 0, K::Class, "", "4.14"},
    {"SortedDictionary", 2, K::Class, "IReadOnlyCollection<DictionaryEntry<$0,$1>>", "4.17"},
    {"SortedSet", 1, K::Class, "IReadOnlyCollection<$0>", "4.18"},
    {"FrozenArray", 1, K::Class, "IEnumerable<$0>", "4.19"},
    {"Counter", 1, K::Class, "IEnumerable<DictionaryEntry<$0,int>>", "4.20"},
    {"OwningSlotMap", 1, K::Class, "IEnumerable<$0>,IOwningEnumerable<$0>", "4.21"},
    {"IGrouping", 2, K::Interface, "IEnumerable<$1>", "5"},
    {"IOrderedEnumerable", 1, K::Interface, "IEnumerable<$0>", "5"},
    {"CancellationTokenSource", 0, K::Class, "", "6.1"},
    {"TimeoutException", 0, K::Class, "Exception,IFailure", "6.1"},
    {"Mutex", 0, K::Class, "", "6.2"},
    {"Lock", 0, K::Class, "", "6.2"},
    {"Semaphore", 0, K::Class, "", "6.3"},
    {"SemaphoreToken", 0, K::Class, "", "6.3"},
    {"Atomic", 1, K::Class, "", "6.4"},
    {"AtomicInteger", 1, K::Class, "", "6.4"},
    {"IEvent", 1, K::Interface, "", "6.5"},
    {"IAsyncEvent", 1, K::Interface, "", "6.5"},
    {"EventSource", 1, K::Class, "IEvent<$0>", "6.5"},
    {"AsyncEventSource", 1, K::Class, "IAsyncEvent<$0>", "6.5"},
    {"ISharedEvent", 1, K::Interface, "", "6.5"},
    {"SharedEventSource", 1, K::Class, "ISharedEvent<$0>", "6.5"},
    {"TaskCompletionSource", 1, K::Class, "", "6.6"},
    {"OwningTaskCompletionSource", 1, K::Class, "", "6.6"},
    {"TaskCompletionSource", 0, K::Class, "", "6.6"},
    {"Task", 0, K::Class, "", "6.7"},
    {"Task", 1, K::Class, "Task", "6.7"},
    {"OwningTask", 1, K::Class, "Task", "6.7"},
    {"Domain", 0, K::Class, "", "6.8"},
    {"DomainFaultedException", 0, K::Class, "Exception", "6.8"},
    {"DomainFailedException", 0, K::Class, "DomainFaultedException,IFailure", "6.8"},
    {"Channel", 1, K::Class, "", "6.9"},
    {"ChannelSender", 1, K::Class, "", "6.9"},
    {"ChannelClosedException", 0, K::Class, "Exception,IFailure", "6.9"},
    {"ChannelFullException", 0, K::Class, "Exception,IFailure", "6.9"},
    {"TaskScope", 0, K::Class, "IAsyncDisposable", "6.10"},
    {"Locked", 1, K::Class, "", "6.11"},
    {"LockGuard", 1, K::Class, "", "6.11"},
    {"RwLocked", 1, K::Class, "", "6.11"},
    {"ReadGuard", 1, K::Class, "", "6.11"},
    {"WriteGuard", 1, K::Class, "", "6.11"},
    {"Parallel", 0, K::Class, "", "6.12"},
    {"Stream", 0, K::Class, "", "7.1"},
    {"FileStream", 0, K::Class, "Stream", "7.2"},
    {"File", 0, K::Class, "", "7.3"},
    {"TextReader", 0, K::Class, "", "7.4"},
    {"TextWriter", 0, K::Class, "", "7.4"},
    {"Directory", 0, K::Class, "", "7.4"},
    {"Path", 0, K::Class, "", "7.4"},
    {"Stopwatch", 0, K::Class, "", "8.1"},
    {"Debug", 0, K::Class, "", "8.2"},
    {"Range", 1, K::Record, "IEnumerable<$0>", "9.8"},
    {"CString", 0, K::Class, "", "10.1"},
    {"WString", 0, K::Class, "", "10.2"},
    {"RawBytes", 0, K::Class, "", "10.3"},
    {"Interop", 0, K::Class, "", "10.6"},
}};
}  // namespace declared_bases_detail
using declared_bases_detail::kBuiltinDeclaredTypes;

// The row of the built-in type `head` at `arity` type arguments; null when
// the table has no such type.
// per §5.1, §14.2 rule 1 and rule 3
inline const BuiltinDeclaredType* builtinDeclaredType(std::string_view head,
                                                      std::size_t arity) {
    for (const auto& row : kBuiltinDeclaredTypes)
        if (row.head == head && row.arity == arity) return &row;
    return nullptr;
}

}  // namespace bezel::common
