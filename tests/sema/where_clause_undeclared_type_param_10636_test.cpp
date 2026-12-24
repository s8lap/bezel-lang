// Issue #10636 — a `where` clause that names an UNDECLARED type parameter is
// accepted and constrains nothing (§14.2, §26.4, Appendix A.3, v0.361).
//
// Appendix A.3's `GenericConstraints ::= "where" Identifier ":" Constraint
// ("," Constraint)* ","?` binds the constrained identifier to a type
// parameter, and §14.2's constraint is a requirement on the declaration's own
// parameters ("The `where` clause restricts the substitutions a type parameter
// accepts"). A clause naming any other identifier constrains NOTHING: the
// constraint is keyed by parameter NAME (SymbolCollection's `collectGenericParams`
// re-keys each clause onto the parameter symbol of the same name), so a clause
// whose name matches no parameter finds no parameter and is dropped — and the
// declaration then admits exactly the type arguments the author believed it
// excluded.
//
// §26.4's exclusivity sentence, and #6585's 2026-10-19 ruling (which asks for
// exactly this measurement), make the diagnostic the ORDINARY unresolved-name
// error: a bare identifier in a `where` clause's parameter position must
// resolve — to a type parameter of the declaration — or it is "unresolved type
// name `X`". No other position binds implicitly (§26.4: "This is the only
// implicit type-parameter binding in the language"), so a name that resolves
// to nothing here is an unresolved name, not a fresh parameter.
//
// The rows below are RED on the base: the base ACCEPTS every one of these
// declarations, and admits the type arguments the author believed the clause
// excluded.
//
// Oracle: the reject rows count the diagnostics carrying the needle (exact
// count, so a missing OR a doubled report fails); a program that COMPILES
// returns -1 from `errorsWith`, so a base that accepts the declaration cannot
// pass these rows.

#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// Number of errors containing `needle`, or -1 if the program ran.
int errorsWith(const std::string& program, const char* needle) {
    auto r = runAot(program);
    if (r.ran) return -1;
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            ++n;
    return n;
}

const std::string kMain =
    "class C public static method Main(): int return 0; end Main; end C;";

}  // namespace

// The issue's literal repro: the declaration's own type parameter is `E`, the
// constraint names `T` — a typo in the parameter's name, which the base
// accepts and which constrains nothing. The use site (`IFoo<int>`) is the
// discriminator the issue quotes: the constraint that names a DECLARED
// parameter is enforced, the one that names an UNDECLARED one is not.
BEZEL_TEST(where_clause_undeclared_type_param_10636,
           interface_where_clause_naming_undeclared_param_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(std::string("module M; "
                               "public interface IFoo<E> where T: class "
                               "end IFoo; "
                               "public interface IUse: IFoo<int> end IUse; ") +
                       kMain,
                   "unresolved type name `T`"),
        1);
}

// The same silence with NO type parameter at all: `T` names nothing, and the
// declaration is accepted.
BEZEL_TEST(where_clause_undeclared_type_param_10636,
           interface_without_type_parameter_where_clause_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(std::string("module M; "
                               "public interface IFoo: IEquatable<int> "
                               "where T: class end IFoo; ") +
                       kMain,
                   "unresolved type name `T`"),
        1);
}

// A generic declaration whose clause names a DIFFERENT declared parameter:
// the constraint is dropped exactly as the undeclared one is.
BEZEL_TEST(where_clause_undeclared_type_param_10636,
           generic_interface_where_clause_naming_other_param_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(std::string("module M; "
                               "public interface IFoo<T>: IEquatable<int> "
                               "where U: class end IFoo; ") +
                       kMain,
                   "unresolved type name `U`"),
        1);
}

// A type alias's `where` clause names the alias's own parameters and only
// those (§27.8) — the same silence, one declaration kind over.
BEZEL_TEST(where_clause_undeclared_type_param_10636,
           type_alias_where_clause_naming_undeclared_param_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(std::string("module M; type A<E> := E where T: class; ") +
                       kMain,
                   "unresolved type name `T`"),
        1);
}

// §11.6: "The enclosing type's type parameters are therefore NOT in scope in
// a nested type's declaration — its base list, `where` clauses, fields,
// member signatures and bodies, and those of the types nested in it." So a
// nested type's `where` clause naming the enclosing type's parameter names
// nothing there either — and the base accepted it, dropping the constraint.
//
// The refusal is §11.6's, and it NAMES the rule (fix #10702): the clause
// site used to say "unresolved type name `E`" — a name that IS resolved (to
// the enclosing type's parameter, which is then out of scope there) — and
// named no rule. The row's VERDICT is unchanged (the declaration is still
// refused, with exactly one message); its EXPECTED TEXT is §11.6's sentence.
BEZEL_TEST(where_clause_undeclared_type_param_10636,
           nested_type_where_clause_naming_enclosing_param_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(std::string("module M; "
                               "public class Outer<E> "
                               "  public class Inner where E: class "
                               "end Inner; "
                               "end Outer; ") +
                       kMain,
                   "nested type `Inner` references type parameter `E` of its "
                   "enclosing type `Outer.1`"),
        1);
}
