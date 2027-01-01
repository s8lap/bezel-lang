// Issues #8756, #9358, #5518 — a store of a function-typed local was judged by every
// assignment to that local: a program that assigned a capture-free value before the
// store was refused, and a value that came through a conditional, a `const`, a `??`,
// a call or a `move` was not seen at all.
//
// §39.1, *Provenance* (v0.390), clause 6: "A local or parameter contributes, at each
// read, the union of the sets of the forms the flow analysis traces it to, over every
// assignment that reaches the read — a captured local or parameter over every
// assignment to it in any body".
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -1; end destructor;
  public method Get(): int => N;
end C;
public class K
  private _n: int := 7;
  public F: () -> int := K.One;
  public owned Fs: Array<() -> int> := new Array<() -> int>();
  public static method One(): int => 1;
  public static method Put(out f: () -> int) f := K.One; end Put;
  public method Go(p: C, call: () -> int, n: int): int
    var t := 0;
    using var d := new C(5);
    )" + body + R"(
    for var g in Fs do t := t + g(); end;
    return t + F();
  end Go;
  public static method Main()
    using var k := new K();
    using var c := new C(2);
    Console.WriteLine(k.Go(c, K.One, 4));
  end Main;
end K;
)";
}

std::vector<std::pair<std::string, std::string>> programs(
    const std::vector<std::string>& bodies) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const std::string& body : bodies) out.emplace_back(body, program(body));
    return out;
}

}  // namespace

BEZEL_TEST(function_local_reaching_values,
           an_assignment_that_does_not_reach_the_store_is_no_source_spec_39_1) {
    std::vector<bezel::test::AcceptedProgram> accepted;
    for (const auto& [body, output] : std::vector<std::pair<std::string, std::string>>{
             {"var f := lambda(): int => p.N; t := f(); f := K.One; Fs.Add(f); F := f;",
              "4\n"},
             {"var f := K.One; Fs.Add(f); f := lambda(): int => p.N; t := f();", "4\n"},
             {"var f := call; t := f(); if n > 3 then f := K.One; else f := K.One; end; "
              "F := f;",
              "2\n"},
             {"var f := lambda(): int => p.N; try t := f(); f := K.One; "
              "catch e: Exception => f := K.One; end; Fs.Add(f);",
              "4\n"},
             {"var f := K.One; for var j in 0..<2 do f := lambda(): int => p.N; "
              "t := t + f(); f := K.One; Fs.Add(f); end;",
              "7\n"},
             {"var f := lambda(): int => p.N; t := f(); K.Put(out f); Fs.Add(f);",
              "4\n"},
             {"call := K.One; F := call;", "1\n"},
         })
        accepted.push_back({body, program(body), output});
    BEZEL_EXPECT_EQ(bezel::test::wrongRuns(accepted), std::string{});
}

BEZEL_TEST(function_local_reaching_values, a_captured_parameter_reaches_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "var f := (if n > 3 then lambda(): int => p.N else K.One); Fs.Add(f);",
                "var f := K.One; f := (case n of 4 => p.Get, _ => K.One); Fs.Add(f);",
                "var h: (() -> int)? := p.Get; var f := h ?? K.One; F := f;",
                "var f := p.Get; F := move f;",
                "var mk := lambda(): () -> int => p.Get; Fs.Add(mk());",
            }),
            "captures `p`, a plain (borrowing) parameter"),
        std::string{});
}

BEZEL_TEST(function_local_reaching_values, an_owned_object_reaches_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "var f := d.Get; if n > 9 then f := K.One; end; F := f;",
                "var f := K.One; for var j in 0..<n do F := f; f := d.Get; end;",
                "var f := K.One; try t := 8 / n; catch e: Exception => f := d.Get; end; "
                "F := f;",
                "var f := lambda(): int => (case d.Get() of 1 => 2, _ => 3); F := f;",
                "F := lambda(): int => $\"{d.N}\".Length;",
                "var f := d.Get; F := move f;",
            }),
            "borrow of `d` stored into a field would outlive its source"),
        std::string{});
}

BEZEL_TEST(function_local_reaching_values, the_receiver_reaches_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "var f := lambda(): int => _n; Fs.Add(f);",
                "var f := K.One; if n > 3 then f := lambda(): int => _n; end; F := f;",
                "var f := lambda(): int => _n; var g := lambda(): int => f(); F := g;",
                "var mk := lambda(): () -> int => lambda(): int => _n; F := mk();",
            }),
            "is held by"),
        std::string{});
}

BEZEL_TEST(function_local_reaching_values,
           plain_function_parameter_reaches_spec_40_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            programs({
                "const f := call; F := f;",
                "var f := K.One; for var j in 0..<n do F := f; f := call; end;",
                "var h: (() -> int)? := null; F := h ?? call;",
                "var f := call; F := move f;",
                "var g := K.One; var f := lambda(): int => g(); F := f; g := call;",
            }),
            "parameter `call` is call-bounded"),
        std::string{});
}
