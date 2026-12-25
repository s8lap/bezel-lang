// fix #11474, #2719 (§22.3, §23.3, §27.5, v0.377): a setter's `value` that the setter hands
// to a `ref` parameter, with and without a lambda beside it.
//
// THE RULES.
//   §23.3: "The implicit setter parameter is `value`. It is a parameter of the setter".
//   §22.3: a `ref` argument is the caller's variable.
//   §27.5: one variable, inside the lambda and outside.
//
// THE DEFECT. `value` is a borrow, and the callee's write releases the string or function
// it displaces: that was the caller's reference. A cell was not made before the call, so
// the lambda did not see the write.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("Sanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The program: `cls`, then `Run(n)` in `members`; it folds `Run(0 .. 11)` over 200 turns.
std::string program(const std::string& cls, const std::string& members,
                    bool async = false) {
    const std::string wait = async ? "await " : "";
    return "module M;\nimport System;\nimport System.Collections.Generic;\n"
           "import System.Threading.Tasks;\n" + cls + R"(
public class C
  public static method Str(n: int): string => n.ToString();
  public static method Fn(n: int): () -> int => lambda(): int => n;
  public static method Ap(f: () -> int): int => f();
  public static method RW(ref x: string, f: () -> int): int
    var k := f(); x := x + "a"; return k * 10 + f();
  end RW;
  public static method RF(ref x: () -> int, f: () -> int): int
    var k := f(); x := C.Fn(k + 1); return k * 10 + f();
  end RF;
  public static method Do(f: () -> ()) f(); end Do;
  public static method Norm(ref x: string) if x.Length = 0 then x := "none"; end; end Norm;
)" + members + "\n  public static " + (async ? "async " : "") +
           "method Main(): " + (async ? "Task<int>" : "int") + R"(
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + )" + wait + R"(C.Run(r mod 12)) mod 1000003; end;
    Console.WriteLine(a); return 0;
  end Main;
end C;
)";
}

// The issue's shape: the call writes and captures `value`. Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, issue_11474_string_value_spec_23_3) {
    expectClean(program(R"(public class K
  public property R: int;
  public constructor() R := 0; end constructor;
  public property V: string
   get => "";
   set => do
    R := C.RW(ref value, lambda(): int => value.Length) * 10 + value.Length;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R;
  end Run;)"), "23719\n");
}

// The caller assigns a literal. Without the fix the write is lost.
BEZEL_TEST(setter_value_passed_by_ref_11474, issue_11474_literal_value_spec_27_5) {
    expectClean(program(R"(public class K
  public property R: int;
  public constructor() R := 0; end constructor;
  public property V: string
   get => "";
   set => do
    R := C.RW(ref value, lambda(): int => value.Length) * 10 + value.Length;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := "ab"; return k.R + n;
  end Run;)"), "909513\n");
}

// No lambda: the callee releases what it finds in `value`, which is the caller's.
// Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, nullable_string_value_no_lambda_spec_22_3) {
    expectClean(program(R"(public class K
  public property R: int;
  public constructor() R := 0; end constructor;
  public property V: string?
   get => null;
   set => do
    if C.Flip(ref value) and value = null then R := 1; else R := value!.Length + 1; end;
   end;
  end V;
end K;)", R"(  public static method Flip(ref x: string?): bool
    if x = null then x := C.Str(555); else x := null; end; return true;
  end Flip;
  public static method Run(n: int): int
    using var k := new K(); if n mod 2 = 0 then k.V := null; else k.V := C.Str(n); end; return k.R;
  end Run;)"), "667726\n");
}

// A function type; the closure outlives the setter. Without the fix: heap-use-after-free.
BEZEL_TEST(setter_value_passed_by_ref_11474, function_value_kept_by_a_closure_spec_27_5) {
    expectClean(program(R"(public class K
  public property R: int;
  public property F: () -> int;
  public constructor() R := 0; F := C.Fn(0); end constructor;
  public property V: () -> int
   get => C.Fn(0);
   set => do
    R := C.RF(ref value, lambda(): int => value()); F := lambda(): int => value(); value := C.Fn(value() + 1);
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Fn(n); return k.R * 10 + k.F();
  end Run;)"), "545475\n");
}

// A setter that is a function of its own. Without the fix: heap-use-after-free.
BEZEL_TEST(setter_value_passed_by_ref_11474, virtual_setter_closure_kept_spec_23_3) {
    expectClean(program(R"(public class K
  public property R: int;
  public property F: () -> int;
  public constructor() R := 0; F := C.Fn(0); end constructor;
  public virtual property V: string
   get => "";
   set => do
    R := C.RW(ref value, lambda(): int => value.Length); F := lambda(): int => value.Length; var q := C.RW(ref value, F); R := R + q;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R * 10 + k.F();
  end Run;)"), "527489\n");
}

// Without the fix: heap-use-after-free.
BEZEL_TEST(setter_value_passed_by_ref_11474, static_setter_spec_23_3) {
    expectClean(program(R"(public class K
  public static property R: int := 0;

  public static property V: string
   get => "";
   set => do
    var t := C.RW(ref value, lambda(): int => value.Length);
    R := t * 100 + value.Length;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    K.V := C.Str(n); return K.R;
  end Run;)"), "232629\n");
}

// Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, interface_setter_spec_11_2) {
    expectClean(program(R"(public interface IV
  property V: string;
end IV;
public class K: IV
  public property R: int;
  public constructor() R := 0; end constructor;
  public property V: string get => ""; set => do R := C.RW(ref value, lambda(): int => value.Length) + value.Length; end; end V;
end K;)", R"(  static method Put(v: IV, s: string) v.V := s; end Put;
  static method Run(n: int): int
    using var k := new K(); C.Put(k, C.Str(n)); return k.R;
  end Run;)"), "2828\n");
}

// `k[1] += s` passes the new string to the setter. Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, compound_indexer_assignment_spec_23_4) {
    expectClean(program(R"(public class K
  public property R: int; public property S: string;
  public constructor() R := 0; S := "x"; end constructor;
  public property [i: int]: string
   get => S;
   set => do
    R := C.RW(ref value, lambda(): int => value.Length); S := value;
   end;
  end;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k[1] += C.Str(n); k[2] += "q"; return k.R * 100 + k.S.Length;
  end Run;)"), "307202\n");
}

// An indexer's own parameter of a function type; no lambda captures it.
// Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, indexer_function_parameter_spec_23_4) {
    expectClean(program(R"(public class K
  public property R: int;
  public constructor() R := 0; end constructor;
  public property [p: () -> int]: int
   get => R;
   set => do C.Bump(ref p); R := p() + value; end;
  end;
end K;)", R"(  public static method Bump(ref x: () -> int) x := C.Fn(x() + 1); end Bump;
  public static method Run(n: int): int
    using var k := new K(); var g := C.Fn(n); k[g] := 1; k[g] := 2; return k.R * 10 + g();
  end Run;)"), "513881\n");
}

// Without the fix: an over-release.
BEZEL_TEST(setter_value_passed_by_ref_11474, value_written_in_try_and_finally_spec_31_2) {
    expectClean(program(R"(public class K
  public property R: int;
  public constructor() R := 0; end constructor;
  public property V: string
   get => "";
   set => do
    try R := C.RW(ref value, lambda(): int => value.Length);
    finally value := value + "ff"; R := R + C.RW(ref value, lambda(): int => value.Length); end;
    R := R + value.Length;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R;
  end Run;)"), "461307\n");
}

// The callee gives an empty string a default, so on most calls it writes nothing.
// The setter's reference must go back all the same.
BEZEL_TEST(setter_value_passed_by_ref_11474, callee_that_does_not_write_spec_22_3) {
    expectClean(program(R"(public class K
  public property R: int; public property S: string;
  public constructor() R := 0; S := ""; end constructor;
  public property V: string
   get => S;
   set => do C.Norm(ref value); S := value; R := value.Length; end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R * 10 + k.S.Length;
  end Run;)"), "779776\n");
}

// The same call inside a lambda, in a virtual setter. The cell gives the string back once.
BEZEL_TEST(setter_value_passed_by_ref_11474, ref_inside_a_lambda_that_does_not_write_spec_27_5) {
    expectClean(program(R"(public class K
  public property R: int; public property S: string;
  public constructor() R := 0; S := ""; end constructor;
  public virtual property V: string
   get => S;
   set => do C.Do(lambda() => do C.Norm(ref value); end); S := value; R := value.Length; end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R * 10 + k.S.Length;
  end Run;)"), "779776\n");
}

// An indexer's own string parameter, kept by a closure and then replaced by a callee.
BEZEL_TEST(setter_value_passed_by_ref_11474, virtual_indexer_parameter_kept_by_a_closure_spec_23_4) {
    expectClean(program(R"(public class K
  public property R: int; public property F: (() -> int)?;
  public constructor() R := 0; F := null; end constructor;
  public virtual property [q: string]: int
   get => R;
   set => do
    for var j in 0..<2 do F := lambda(): int => q.Length; C.RW(ref q, lambda(): int => 1); end;
    R := q.Length + value;
   end;
  end;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k[C.Str(n)] := 1; var f := k.F;
    return k.R * 10 + (if f <> null then f() else 0);
  end Run;)"), "123518\n");
}

// A `return;` in an inlined setter runs the `finally` and gives the reference back.
// Without the fix the `finally` does not run.
BEZEL_TEST(setter_value_passed_by_ref_11474, return_leaves_a_try_spec_31_2) {
    expectClean(program(R"(public class K
  public property R: int; public property S: string;
  public constructor() R := 0; S := ""; end constructor;
  public property V: string
   get => S;
   set => do 
    try C.Norm(ref value); if value.Length = 1 then return; end; R := R + 1;
    finally R := R + 10 * value.Length; end;
   end;
  end V;
end K;)", R"(  static method Run(n: int): int
    using var k := new K(); k.V := C.Str(n); return k.R;
  end Run;)"), "112782\n");
}

// A `try` with a `yield` in its body goes on after the `finally`: the exit mode that
// the try stored at its entry is gone when the iterator resumes.
BEZEL_TEST(setter_value_passed_by_ref_11474, return_in_a_setter_inside_an_iterators_try_spec_31_2) {
    expectClean(R"(module M;
import System;
import System.Collections.Generic;
public class D
  private _n: string;
  public constructor(n: string) _n := n; C.W("+" + n); end constructor;
  destructor C.W("-" + _n); end destructor;
end D;
public static class C
  public static method W(s: string) Console.Write(s); end W;
  public static method Mk(n: int): string => n.ToString();
end C;
public class K
  public constructor() end constructor;
  public property [i: int]: string
    get => "";
    set => do
      using var a := new D("a");
      C.W("b");
      return;
    end;
  end;
end K;
public static class P
  static method It(n: int): IEnumerable<int>
    using var k := new K(); using var o := new D("o");
    try k[0] := C.Mk(n); C.W("A"); yield return 1; k[0] := C.Mk(1); C.W("B"); yield return 2; finally C.W("F"); end;
    k[0] := C.Mk(4); C.W("G"); yield return 3;
  end It;
  static method Go(n: int)
    try for var e in P.It(n) do C.W(e.ToString()); if n = 3 and e = 2 then break; end; end; catch InvalidOperationException => C.W("c") end; C.W("E");
  end Go;
  public static method Main(): int
    P.Go(1); C.W("|");
    return 0;
  end Main;
end P;
)", "+o+ab-aA1+ab-aB2F+ab-aG3-oE|");
}

}  // namespace
