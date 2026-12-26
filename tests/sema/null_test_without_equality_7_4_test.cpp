// `r = null` and `r <> null` were refused on a nullable record, choice or
// token whose type has no equality, although `r is null` was accepted.
//
// §7.4: each is "a null test in either spelling", which compares no value.
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(null_test_without_equality,
           either_spelling_tests_a_record_or_choice_spec_7_4) {
    const auto r = runAot(R"(module M;
public class C public X: int := 5; end C;
public record E
  public V: C?;
  public constructor(v: C?) V := v; end constructor;
end E;
public choice Q A(v: () -> int), B; end Q;
public class Program
  static method Tests(e: E?, q: Q?): string
    => $"{e = null} {e <> null} {null = q} {null <> q}";
  public static method Main(): int
    Console.WriteLine(Tests(null, null));
    Console.WriteLine(Tests(new E(null), Q.B));
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "True False True False\nFalse True False True\n");
}
