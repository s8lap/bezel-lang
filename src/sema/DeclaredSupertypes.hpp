#pragma once

// The declared-supertype relation: the types a named type is declared to
// derive from, implement or extend, at its own type arguments.
//
// Spec §5.1 *Reference conversions* (v0.377) lists, for named types, "class
// to base class, transitively", "a type to an interface it implements or
// conforms to: classes by declaration or inheritance (... including the
// compiler-generated `IDisposable`, §37.1); records and enums by declaration"
// and "interface to extended interface, directly or transitively". §14.2
// *Interface conformance* says a type conforms to an interface "exactly when"
// its declaration lists it (rules 1 to 4 and 7), and that "`IDisposable` is
// the only interface a class conforms to unlisted". So whether one named type
// reaches another is read off declarations, and this is the one place that
// reads them: a user type's inheritance clause (TypeSymbol), a built-in
// type's clause as the standard library document declares it
// (common/BuiltinDeclaredBases.hpp), the built-in exception parents
// (common::builtinExceptionParentOf) and the generated `IDisposable`.
//
// The answer has three values. NotReached is given only when the
// declarations that could reach the target were read in full, and the target
// is a type whose head the relation can name: a user type, a built-in with a
// row, a built-in exception or a standard-library value type. Two sources are
// read in part. An exception class has its class chain and the generated
// `IDisposable`, and may carry the `IFailure` marker that the documents state
// in prose (§31.4): it reaches `IFailure` or not, unknown, and nothing else
// unlisted. A standard-library value type without a row is a record: it
// reaches no class and no other record (§9.6; stdlib §4.14: "Bezel has no
// implicit record-to-record conversions"), and no user interface (§14.2
// rule 2: its library declaration names what it conforms to). Its library
// interfaces are not read here. Anything else the relation does not know (a
// type parameter, a built-in without a row) makes the answer Unknown, and a
// reader then concludes nothing from it.
//
// The relation is about heads and the arguments the declarations pass up.
// Whether `I<S>` converts to `I<T>` is §12.9's question, asked by the
// reader on the instantiations this relation returns.
// per §5.1, §14.2, §37.1

#include <memory>
#include <string_view>
#include <vector>

#include "sema/TypeRef.hpp"

namespace bezel::sema {

class SemaContext;

enum class SupertypeReach {
    Reached,     // the target's head is the source's or one of its supertypes'
    NotReached,  // every declaration was read and none names the target's head
    Unknown,     // a declaration on the way is outside the relation
};

class DeclaredSupertypes {
public:
    explicit DeclaredSupertypes(SemaContext& ctx) : ctx_(ctx) {}

    // Every declared supertype of a type, transitively, at the type's own
    // arguments. Never the type itself and never `Object`.
    struct Closure {
        std::vector<const TypeRef*> types;
        // Every declaration on the way was read in full.
        bool complete = false;
        // Every class and record the type reaches is in `types`; of the
        // interfaces some may be missing.
        bool classesComplete = false;
        // Heads a declaration on the way may reach though no list names
        // them: `IFailure` for an exception class, which the documents mark
        // in prose (§31.4).
        std::vector<std::string_view> unlisted;
        std::vector<std::unique_ptr<TypeRef>> owned;  // the refs built here
    };
    Closure closureOf(const TypeRef* t);

    // Does `from` reach a type with the head of `to`? `instantiations`
    // holds each such type, `from` itself when the heads are the same. The
    // nullability of the two is not read.
    struct Reach {
        SupertypeReach verdict = SupertypeReach::Unknown;
        std::vector<const TypeRef*> instantiations;
        Closure closure;  // owns what `instantiations` points into
    };
    Reach reach(const TypeRef* from, const TypeRef* to);

    // Does the head of `to` derive from, implement or extend the head of
    // `from`? Such a conversion is a downcast: no implicit conversion (§5.1),
    // and yet not one a reader may refuse on the two types alone, because a
    // type test narrows the value where it holds (§7.4, §12.7).
    bool isDowncast(const TypeRef* from, const TypeRef* to);

    // The same named type, type arguments apart: one declaration for two user
    // types, one name and one argument count for two built-in types.
    bool sameHead(const TypeRef* a, const TypeRef* b) const;

private:
    bool isUserDeclared(const TypeRef* t) const;
    bool sameInstantiation(const TypeRef* a, const TypeRef* b) const;
    // How much of `t`'s own declaration was read into `out`.
    enum class Read { All, AllButInterfaces, NotAll };
    Read directSupertypes(const TypeRef* t, Closure& into,
                          std::vector<const TypeRef*>& out);
    const TypeRef* builtinRef(Closure& into, std::string_view head,
                              std::vector<TypeRef*> args);
    // A base of a built-in row at the arguments `args`; null when the
    // expression names something this compiler cannot build.
    TypeRef* buildBase(Closure& into, std::string_view& expr,
                       const std::vector<TypeRef*>& args);
    bool headIsKnown(const TypeRef* t) const;
    // A class, a record, an enum or a choice: never an interface.
    bool isCertainlyNotInterface(const TypeRef* t) const;

    SemaContext& ctx_;
};

}  // namespace bezel::sema
