// Issue #10642 — an EXTENSION BLOCK's `where` clause naming an UNDECLARED
// name is accepted and constrains nothing (§14.2, §26.4, Appendix A.3,
// v0.361).
//
// THE RULE
// ========
// Appendix A.3's `GenericConstraints ::= "where" Identifier ":"
// Constraint ("," Constraint)* ","?` binds the constrained identifier to a
// type parameter, and §14.2's constraint is a requirement on the declaration's
// OWN parameters ("The `where` clause restricts the substitutions a type
// parameter accepts"). A clause naming any other identifier constrains
// NOTHING: the constraint is keyed by parameter NAME
// (SymbolCollection's `collectGenericParams` re-keys each clause onto the
// parameter symbol of the same name), so a clause whose name matches no
// parameter finds no parameter and is dropped — and the declaration then
// admits exactly the type arguments the author believed the clause excluded.
//
// The sibling fix for the TYPE-DECLARATION and TYPE-ALIAS arms is #10636
// (`d8c619324`): `Resolver::checkGenericConstraintTargets()`
// (src/sema/TypeResolution_Checks.cpp) refuses a clause whose constrained
// identifier is not one of the declaration's OWN type parameters, with the
// ORDINARY unresolved-name error `unresolved type name `X``.
//
// §26.4's exclusivity sentence, and #6585's 2026-10-19 ruling, make that
// diagnostic the right one here too: no other position binds implicitly
// (§26.4: "This is the only implicit type-parameter binding in the
// language"), so a name that resolves to nothing in a `where` clause's
// parameter position is an unresolved name, not a fresh parameter.
//
// THE BLOCK'S OWN PARAMETERS
// ==========================
// An extension block has NO `genericParams` of its own — `ast::ExtensionDecl`
// (src/ast/Node.hpp) carries no such field, and `ExtensionSymbol`'s own
// `genericParams` is empty per A.3 (src/sema/Symbol.hpp). The block's
// parameters are the names its HEAD binds, and §26.4's binding rule for a
// head is RECURSIVE: the head's type ARGUMENTS bind the names they mention,
// at any nesting depth through generic arguments — `extension IFoo<Box<T>>`
// binds `T`.
//
// The set is therefore read where it is made: `Resolver::
// bindExtensionTargetTypeParams` (src/sema/TypeResolution_Names.cpp) — the
// one place §26.4's rule lives — registers each name the head binds in the
// block's scope as the house's generic-parameter MARKER. The check reads that
// scope, so there is no second copy of the recognition rule to drift.
//
// THE ROWS
// ========
// The reject rows count the diagnostics carrying the needle (an exact count,
// so a missing OR a doubled report fails the row); a program that COMPILES
// returns -1 from `errorsWith`, so a base that accepts the declaration cannot
// pass them.
//
// The suite's one BOUNDARY CONTROL is the MIRROR a naive fix breaks: a clause
// naming the block's OWN (bound) parameter must still be ADMITTED — §26.4's
// binding rule is what makes the constraint mean anything, so a fix that
// refused every clause would refuse the language's own spelling. It runs 200
// rounds and asserts the printed value, so the leak oracle has something to
// observe.
//
// The ADMITTING TWINS — the same shapes with a legal value — are GREEN on
// the base, so they are not gtest rows (lane contract §7): they are left for
// the harvest lane under this lane's probe directory
// (`corpus-candidates/`).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Number of ERROR diagnostics containing `needle`, or -1 if the program ran.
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

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro: the block's head binds `T`, and the clause names
// `U` — a name the block binds nowhere. The base ACCEPTS it and drops the
// constraint.
BEZEL_TEST(where_clause_extension_block_undeclared_param_10642,
           extension_where_clause_naming_undeclared_param_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(
            "module M; "
            "public interface IFoo<T> end IFoo; "
            "extension IFoo<T> where U: class "
            "  public method M(): int => 0; "
            "end; "
            "class C public static method Main(): int return 0; end Main; end C;",
            "unresolved type name `U`"),
        1);
}

// The same hole with a head that binds NO parameter at all: `T` names
// nothing, and the clause is dropped exactly as it is in the row above.
BEZEL_TEST(where_clause_extension_block_undeclared_param_10642,
           extension_without_bound_parameter_where_clause_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(
            "module M; "
            "public interface IFoo<T> end IFoo; "
            "extension IFoo<int> where T: class "
            "  public method M(): int => 0; "
            "end; "
            "class C public static method Main(): int return 0; end Main; end C;",
            "unresolved type name `T`"),
        1);
}

// The same rule the type-declaration arm applies: a clause naming a TYPE
// that is in scope is not naming a type parameter, so the constraint is
// dropped — and the declaration is refused with the same ordinary
// unresolved-name error (#10636's rule, extended to the block).
BEZEL_TEST(where_clause_extension_block_undeclared_param_10642,
           extension_where_clause_naming_a_type_in_scope_rejected) {
    BEZEL_EXPECT_EQ(
        errorsWith(
            "module M; "
            "public class Widget end Widget; "
            "public interface IFoo<T> end IFoo; "
            "extension IFoo<T> where Widget: class "
            "  public method M(): int => 0; "
            "end; "
            "class C public static method Main(): int return 0; end Main; end C;",
            "unresolved type name `Widget`"),
        1);
}

// The suite's BOUNDARY CONTROL — the MIRROR a naive fix breaks.
//
// §26.4: the head's type arguments bind the names they mention, so
// `extension IFoo<T>` binds `T` and the block's `where` clause may name it.
// A clause naming the block's OWN parameter must stay ADMITTED — a fix that
// refused every clause would refuse the language's own spelling, and the
// constraint would stop meaning anything.
//
// GREEN on both arms by design; RED under that wrong fix (named in the commit
// body). The program runs 200 rounds and prints on each turn, so the "the
// program did not run" assertion is an observation and not a tautology, and
// the leak oracle has something to observe.
BEZEL_TEST(where_clause_extension_block_undeclared_param_10642,
           extension_where_clause_naming_the_bound_param_is_admitted) {
    auto r = runAot(R"(
module M;
public interface IFoo<T>
end IFoo;
extension IFoo<T> where T: class
  public method M(): int => 0;
end;
public class Program
  public static method Main(): int
    var i := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}
