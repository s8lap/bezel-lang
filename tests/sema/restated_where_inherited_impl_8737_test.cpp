// Spec-derived regression test for issues #8737 / #8738 / #8739
// (spec §14.2 *Constraints on overrides and interface implementations*,
// v0.376).
//
// THE DEFECT. §14.2: "the clauses may instead be restated in an equivalent
// form — the same constraint set per type parameter, compared
// order-insensitively and after type-alias resolution (§27.8)"; "the
// inherited set is read under the implemented interface's or overridden
// base's substitution, its method type parameters renamed positionally".
//
// The comparison read the INHERITED set in the implementing class's terms
// but the RESTATED set in the scope of the class that DECLARES the
// implementation — and a type-parameter reference carries NO declaration
// (`resolveNamed`: "Generic parameter — record as a Named with no
// declaration"), so the two sides were compared by SPELLING across two
// scopes.
//
// The row below is the shape in which that bites: the implementation is
// INHERITED (`class D: Mid<Num>`, `Mid<X>: IQ<X>`), so `Mid`'s restatement
// is written in `Mid`'s scope (`IBox<X>`) while the interface's inherited
// set is read in `D`'s terms (`IBox<Num>`). The restatement IS the same set
// — §14.2 reads the interface's `where S: IBox<T>` under `IQ<X>`'s
// substitution (T := X) and then under `Mid<Num>`'s (X := Num) — and the
// program was REFUSED ("method `Z` implements interface member `Z` and must
// restate an equivalent `where` clause", §14.2).
//
// MEASURED (pre-fix, r49-m41-8737 on cbe24d22b): the program below is
// rejected. With the fix it compiles and prints `1`.
//
// The rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The common fixture: `IBox<T>` (a one-parameter interface) and a concrete
// `Num` to instantiate the generic class with.
const char* kPreamble =
    "interface IBox<T>\n"
    "  static method Make(): owned T;\n"
    "end IBox;\n"
    "class Num\n"
    "  public constructor() end constructor;\n"
    "end Num;\n";

// The interface whose member carries the `where` clause.
const char* kInterface =
    "interface IQ<T>\n"
    "  method Z<S>(a: S): int where S: IBox<T>;\n"
    "end IQ;\n";

// The implementation INHERITED by `D`, restating the interface's set in
// `Mid`'s own scope. §14.2: the restatement is read under the base's
// substitution, so `IBox<X>` here IS the interface's `IBox<T>` under
// `IQ<X>` (T := X).
const char* kImplementation =
    "class Mid<X>: IQ<X>\n"
    "  public method Z<S>(a: S): int where S: IBox<X> => 0;\n"
    "end Mid;\n";

}  // namespace

// §14.2 (v0.376): the inherited implementation's restatement is the same
// constraint set as the interface's — read under the implemented interface's
// substitution, composed to the class the conformance is checked at. The
// program is ADMITTED and prints `1`.
// PRE-FIX: compile refusal ("must restate an equivalent `where` clause").
BEZEL_TEST(sema_restated_where_inherited_impl_8737,
           inherited_implementation_restates_the_interface_set_14_2_v0376) {
    JitResult r = runAot(std::string("module M;\n") + kPreamble + kInterface +
                          kImplementation +
                          "class D: Mid<Num>\n"
                          "end D;\n"
                          "class Prog\n"
                          "  public static method Main(): int\n"
                          "    var d := new D();\n"
                          "    Console.WriteLine(1);\n"
                          "    return 0;\n"
                          "  end Main;\n"
                          "end Prog;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}
