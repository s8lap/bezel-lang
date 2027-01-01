// Issue #8611 — a closure over a live local could not leave the local's scope, and a
// closure over the same local after its `Dispose()` could.
//
// §39.1, the sink rule: a borrow may not reach a location that outlives its source.
// §37.1: the disposed local's storage still ends with its scope.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
)" + members + R"(
public class Program
  public static method Run(c: bool): int
    )" + body + R"(
    return 0;
  end Run;
  public static method Main(): int => Run(true);
end Program;
)";
}

}  // namespace

BEZEL_TEST(closure_over_disposed_escapes_8611,
           store_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field",
              program("using var s := new S(); s.Go(); "
                      "Console.WriteLine(s.F!());",
                      "public class S public F: (() -> int)? := null; "
                      "public owned L: Array<() -> int> := new Array<() -> "
                      "int>(); public method Go() var d := new R(3); "
                      "d.Dispose(); F := lambda() => d.N; end Go; end S;")},
             {"through a local",
              program("using var s := new S(); s.Go(); "
                      "Console.WriteLine(s.F!());",
                      "public class S public F: (() -> int)? := null; "
                      "public owned L: Array<() -> int> := new Array<() -> "
                      "int>(); public method Go() var d := new R(3); "
                      "d.Dispose(); var h := lambda() => d.N; F := h; end "
                      "Go; end S;")}},
            "would outlive its source") +
            notRefused(
                {{"collection in a field",
                  program("using var s := new S(); s.Go(); "
                          "Console.WriteLine(s.L[0]());",
                          "public class S public F: (() -> int)? := null; "
                          "public owned L: Array<() -> int> := new Array<() -> "
                          "int>(); public method Go() var d := new R(3); "
                          "d.Dispose(); L.Add(lambda() => d.N); end Go; end S;")}},
                "carries a borrow of `d`, whose value ends with its scope"),
        std::string{});
}

BEZEL_TEST(closure_over_disposed_escapes_8611,
           store_in_an_outer_local_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"outer local",
              program("var f: () -> int := lambda() => 1; do var d := new "
                      "R(3); d.Dispose(); f := lambda() => d.N; end; "
                      "Console.WriteLine(f());")}},
            "closure capturing `d` is assigned to `f`, which outlives it"),
        std::string{});
}

BEZEL_TEST(closure_over_disposed_escapes_8611,
           return_through_a_local_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"return",
              program("Console.WriteLine(S.Go()());",
                      "public class S public static method Go(): () -> int "
                      "var d := new R(3); d.Dispose(); var h := lambda() => "
                      "d.N; return h; end Go; end S;")}},
            "returned `h` is a closure capturing `d`, which was explicitly disposed"),
        std::string{});
}
