// fix #10081 (spec §14.2 *A type parameter as the type argument* case 2, and
// the *type-bound constraint* rule, v0.361): a naming whose type argument is a
// NULLABLE type parameter of the enclosing METHOD satisfied a type bound that
// the concrete `C<int, User?>` is refused for.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2).
//   "A type-bound constraint — naming a class or interface — implies non-null
//    T"
//   "nullable types `MyClass?` and `IFoo?` are distinct from their
//    non-nullable forms (§7.1) and do not themselves implement the interfaces
//    of their non-nullable counterparts"
//   case 2: "`C<W?>` fails `notnull`, `class`, `value` and every type bound"
//
// THE DEFECT. `Resolver::decideOpenParamTypeBound` (#9209) decides the type
// bound a naming states for an OPEN parameter from the argument PARAMETER's own
// constraints, and after #10065 it refuses a NULLABLE argument for a type
// bound. But it found the argument parameter ONLY in the ENCLOSING TYPE's
// generic-parameter list: a METHOD's own type parameter is a different binding
// (the two lists are one name scope, but two bindings — #2713), so the
// method-level spelling `method M<B>(c: C<B?>?) where B: IFoo` returned early
// and the naming was admitted. The argument binds at the call site (§14.2
// case 1), so `w.M<Impl>(null)` makes the parameter type `C<Impl?>?` — the
// concrete spelling `C<Impl?>` is refused — yet the declaration was admitted
// and the whole program compiled.
//
// ROW (RED on the base: the base ADMITS the program, so the row's
// "the compiler refuses this at the naming" expectation fails there).
//   The issue's literal repro, refused at the naming `C<B?>` (line 19,
//   column 25) with the §14.2 bound diagnostic, and with EXACTLY ONE such
//   diagnostic (the deferred path must not add a second).
//
// The admitting twins (`C<B>` non-null, `C<B>?` with the `?` on the container,
// `where B: class` with `C<B>`) are green on the base and live in the
// conformance corpus — a gtest row that is green on the base pins nothing.
//
// NO LEAK LOOP: the program is REFUSED at compile time, so it never runs and
// allocates nothing at runtime — the 200-iteration leak loop the neighbouring
// runtime rows use has nothing to observe here (the sibling #10065 row is
// shaped the same way).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro (#10081), verbatim.
const std::string kRepro =
    "module M;\n"
    "public interface IFoo\n"
    "  method F(): int;\n"
    "end IFoo;\n"
    "public interface IBar<K>\n"
    "  method G(): K;\n"
    "end IBar;\n"
    "public class Impl(): IFoo, IBar<int>\n"
    "  public method F(): int => 1;\n"
    "  public method G(): int => 2;\n"
    "end Impl;\n"
    "public class Base()\n"
    "end Base;\n"
    "public class Derived(): Base\n"
    "end Derived;\n"
    "public class C<T> where T: IFoo\n"
    "end C;\n"
    "public class W\n"
    "  public method M<B>(c: C<B?>?) where B: IFoo\n"
    "  end M;\n"
    "end W;\n"
    "public class Use\n"
    "  public static method Run()\n"
    "    var w := new W();\n"
    "    w.M<Impl>(null);\n"
    "  end Run;\n"
    "end Use;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// Row — the issue's repro: a NULLABLE method-level type argument (`C<B?>`)
// against the type bound `C<T> where T: IFoo`. The compiler refuses it at
// the naming, with the §14.2 bound diagnostic, exactly once.
BEZEL_TEST(constraint_method_open_param_nullable_argument_10081,
           nullable_method_level_argument_refused_for_type_bound) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: IFoo` (§14.2)"));
    // EXACTLY ONE diagnostic: the deferred path must not add a second one.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands at the naming `C<B?>` (line 19, column 25), not at
    // the call site `w.M<Impl>(null)`.
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":19:25: "));
    // The program never ran, so it produced no output.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}
