// fix #11177 (§30.14 rule 2, v0.376): a field inherited from more than 64
// levels up was not weighed, so a class that is NOT sendable was accepted.
//
// §30.14 rule 2, verbatim: "Every instance field, including inherited fields,
// is: a sendable value type; `string`- or `Type`-typed; an `owned` field whose
// declared type, nullability stripped, is a sendable class type; …" — and
// rule 3: "The class has no function-typed fields, no `Object`-typed or
// interface-typed fields … and no non-`owned` class-typed fields other than
// `Type`-typed ones (a back-reference aliases an object owned in the origin
// domain …)".
//
// The inherited-field walk stopped at 64 levels and read the cut-off as "no
// objection", so a `Klass?` field 66 levels up was never seen: the class was
// reported sendable, and the borrow that field holds crossed a domain
// boundary with it — a data race, in the one rule whose whole purpose is to
// exclude them.
//
// The row is red on the base: the base accepts the program and it prints 7.
// The 65-level shape (the last level the base weighed) and the all-sendable
// chain are corpus candidates, not rows: they are green on the base, so they
// pin nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A chain of `n` classes above the leaf; the borrow sits at the top of the
// chain, `n` levels above the class the constraint is checked on.
std::string chainWithBorrowAtTheTop(int n) {
    std::string src = R"bzl(module M;
import System;
public class Klass
  public property N: int := 1;
end Klass;
public abstract class A0
  private F: Klass? := null;
end A0;
)bzl";
    for (int i = 1; i < n; ++i) {
        src += "public abstract class A" + std::to_string(i) + ": A" +
               std::to_string(i - 1) + "\nend A" + std::to_string(i) + ";\n";
    }
    src += "public sealed class L: A" + std::to_string(n - 1) + "\nend L;\n";
    src += R"bzl(public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class Program
  public static method Main(): int
    Console.WriteLine(S<L>.Ok());
    return 0;
  end Main;
end Program;
)bzl";
    return src;
}

}  // namespace

BEZEL_TEST(sendable_inherited_field_depth_11177,
           borrow_66_levels_up_refused_spec_30_14_rule_2) {
    auto r = runAot(chainWithBorrowAtTheTop(66));
    BEZEL_EXPECT_EQ(
        diagnosticMessageCount(r, "does not satisfy the constraint `where T: sendable`"),
        1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
