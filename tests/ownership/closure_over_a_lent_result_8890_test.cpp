// Issue #8890 — `var b := w.Me(); return lambda() => b.N;` over a plain parameter `w` was
// accepted, and the closure read `w`'s object after the caller had freed it.
//
// §36.5: a call without an owned return lends from its receiver or its arguments. §39.1,
// provenance clause 1: a captured borrow counts by its source, and a function value whose
// source is a plain parameter may not leave the call.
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

BEZEL_TEST(closure_over_a_lent_result_8890,
           returned_closure_over_a_lent_result_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"receiver of a call",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: R): () -> int var b := "
                      "w.Me(); return lambda() => b.N; end G; end U;")},
             {"argument of a static call",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      "public static method Id<T>(k: T): T => k; public "
                      "static method G(w: R): () -> int var b := Id<R>(w); "
                      "return lambda() => b.N; end G; end U;")},
             {"argument of a function value",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: R): () -> int var h := "
                      "lambda(z: R) => z; var b := h(w); return lambda() => "
                      "b.N; end G; end U;")},
             {"`out` location",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      "public static method Set(k: R, out o: R) o := k; end "
                      "Set; public static method G(w: R): () -> int Set(w, "
                      "out var b); return lambda() => b.N; end G; end U;")},
             {"selected call",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: R): () -> int var b := "
                      "(if w.N > 0 then w.Me() else w); return lambda() => "
                      "b.N; end G; end U;")},
             {"later assignment",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: R): () -> int var b: R? "
                      ":= null; b := w.Me(); return lambda() => b!.N; end "
                      "G; end U;")},
             {"loop variable",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G([u]); end; "
                      "Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: Array<R>): () -> int for "
                      "var b in w do return lambda() => b.N; end; return "
                      "lambda() => 2; end G; end U;")},
             {"method reference",
              program("var f: () -> int := lambda() => 1; do using var u := "
                      "new R(1); f := U.G(u); end; Console.WriteLine(f());",
                      "public class U public F: () -> int := lambda() => 1; "
                      " public static method G(w: R): () -> int var b := "
                      "w.Me(); return b.Get; end G; end U;")}},
            "captures `b`, an alias of the plain (borrowing) parameter `w`"),
        std::string{});
}

BEZEL_TEST(closure_over_a_lent_result_8890,
           stored_closure_over_a_lent_result_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field",
              program("var k := new U(); do using var u := new R(1); "
                      "k.P(u); end; Console.WriteLine(k.F());",
                      "public class U public F: () -> int := lambda() => 1; "
                      "public method P(w: R) var b := w.Me(); F := lambda() "
                      "=> b.N; end P; end U;")}},
            "captures `b`, an alias of the plain (borrowing) parameter `w`"),
        std::string{});
}
