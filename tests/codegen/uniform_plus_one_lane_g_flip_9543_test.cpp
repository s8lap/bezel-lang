// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane G - the step-1 FLIP rows: literal repros of campaign:closures-cells issues that the
// R43 prototype (r43-proto-9543, flag BEZEL_PROTO_UNIFORM_FN) turns clean (owner decision
// 2026-11-27: "the step-1 flip rows from the prototype's 43 repro issues that go clean").
//
// STATUS: every row below is RED on r30-c1 BY DESIGN (milestone step 1, CLAUDE.md
// "Per-milestone workflow"). This file is NOT picked before the sink lanes (A-F) land: lane G
// is the flip itself, and these rows go GREEN when function-typed slots, returns and statement
// temporaries follow the uniform +1 protocol (every holder owns one reference; a fresh
// producer is released at the end of its statement unless a slot steals it).
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: function-typed values are runtime-managed
// "regardless of whether they capture" and "carry no disposal obligation"; "Runtime management
// governs the function value itself - the heap-allocated closure object that backs it". So the
// closure object must be released exactly once when its last holder lets go, and must stay
// callable for as long as a holder holds it: a closure that is never released is a leak, one
// released twice or too early is a use-after-free. §28.3's closure bullet and §28.14 decide
// WHICH function values are admitted; every program here is admitted by the compiler today.
//
// THE ORACLE (decided by the spec, not by any prototype). `runAotChecked` (generated-code ASan +
// LSan). A row passes iff the program compiles, runs to exit code 0 with no sanitizer finding,
// and prints the arithmetic the program fixes (hand-derived per row; the comment names the
// issue). Loops run 100-200 times so LeakSanitizer fires.
//
// PROVENANCE. Programs are the issues' literal repros, harvested by
// /var/tmp/bezel-scratch/r43-c111-proto-9543/repros. Of the prototype's 43 clean-under-flip
// issues, only those still failing on r30-c1 are rows (R43 fixed many on base meanwhile); the
// rest are listed in the lane handback. #8883 is NOT a row: its expected verdict is a compile
// error (§28.3 sink rule), not a clean run.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory error fired; a
// marker otherwise (a sanitizer abort produces no stdout, so it can never be mistaken for
// "printed the wrong value").
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace


// #8226: a capturing ternary of lambdas `(if F(i) then lambda... else lambda...)` passed as the predicate of `Where` leaks one closure per call (§28.3, §28.9). Literal repro of #8226, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_flip_8226_ternary_of_capturing_lambdas_passed_to_where_releases_its_closure = R"BZL(
module M;
class C
  static method F(i: int): bool => i mod 2 = 0;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1); a.Add(2); a.Add(3);
    var t := 0;
    var i := 0;
    while i < 200 do
      var k := i mod 3;
      t := t + a.Where((if F(i) then lambda(x: int): bool => x > k else lambda(x: int): bool => x < k)).Count();
      i := i + 1;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8226_ternary_of_capturing_lambdas_passed_to_where_releases_its_closure_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8226_ternary_of_capturing_lambdas_passed_to_where_releases_its_closure), "234\n");
}

// #8481: a function value read through a property getter (`var cmp := b.P`, the getter returns a field) and then reassigned has no consistent ownership (§28.9, accessor faces). Literal repro of #8481, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: heap-use-after-free.
static const char* k_flip_8481_property_getter_function_value_read_into_a_reassigned_local_stays_callable = R"BZL(
module M;
public class Box
  public F: (int, int) -> int := lambda(x: int, y: int) => x - y;
  public property P: (int, int) -> int => F;
end Box;
public class C
  public static method Main(): int
    var b := new Box();
    for var i in 0..<100 do
      var cmp: (int, int) -> int := b.P;
      if i mod 2 = 0 then
        cmp := lambda(x: int, y: int) => y - x;
      end if;
      Console.WriteLine(cmp(1, 2) + b.F(4, 1));
    end for;
    Console.WriteLine("DONE");
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8481_property_getter_function_value_read_into_a_reassigned_local_stays_callable_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8481_property_getter_function_value_read_into_a_reassigned_local_stays_callable), "4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\n4\n2\nDONE\n");
}

// #8674: a closure local with an alias, reassigned, then captured by a lambda is released twice (§28.9, §27.5). Literal repro of #8674, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: ASan/runtime abort (refcount over-release).
static const char* k_flip_8674_reassigned_alias_closure_local_captured_by_a_lambda_is_released_once = R"BZL(
module M;
public class H
  public F: () -> int := lambda() => 0;
  public constructor() end constructor;
end H;
public class C
  public static method Install(h: H, k: int)
    var g: (int, int) -> int := lambda(x: int, y: int) => x - y + k;
    var a: (int, int) -> int := g;
    g := lambda(x: int, y: int) => y - x;
    Console.WriteLine(a(1, 2));
    h.F := lambda() => g(4, 1);
  end Install;
  public static method Main(): int
    using var h := new H();
    for var i in 0..<200 do
      Install(h, i);
      Console.WriteLine(h.F());
    end for;
    Console.WriteLine("DONE");
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8674_reassigned_alias_closure_local_captured_by_a_lambda_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8674_reassigned_alias_closure_local_captured_by_a_lambda_is_released_once), "-1\n-3\n0\n-3\n1\n-3\n2\n-3\n3\n-3\n4\n-3\n5\n-3\n6\n-3\n7\n-3\n8\n-3\n9\n-3\n10\n-3\n11\n-3\n12\n-3\n13\n-3\n14\n-3\n15\n-3\n16\n-3\n17\n-3\n18\n-3\n19\n-3\n20\n-3\n21\n-3\n22\n-3\n23\n-3\n24\n-3\n25\n-3\n26\n-3\n27\n-3\n28\n-3\n29\n-3\n30\n-3\n31\n-3\n32\n-3\n33\n-3\n34\n-3\n35\n-3\n36\n-3\n37\n-3\n38\n-3\n39\n-3\n40\n-3\n41\n-3\n42\n-3\n43\n-3\n44\n-3\n45\n-3\n46\n-3\n47\n-3\n48\n-3\n49\n-3\n50\n-3\n51\n-3\n52\n-3\n53\n-3\n54\n-3\n55\n-3\n56\n-3\n57\n-3\n58\n-3\n59\n-3\n60\n-3\n61\n-3\n62\n-3\n63\n-3\n64\n-3\n65\n-3\n66\n-3\n67\n-3\n68\n-3\n69\n-3\n70\n-3\n71\n-3\n72\n-3\n73\n-3\n74\n-3\n75\n-3\n76\n-3\n77\n-3\n78\n-3\n79\n-3\n80\n-3\n81\n-3\n82\n-3\n83\n-3\n84\n-3\n85\n-3\n86\n-3\n87\n-3\n88\n-3\n89\n-3\n90\n-3\n91\n-3\n92\n-3\n93\n-3\n94\n-3\n95\n-3\n96\n-3\n97\n-3\n98\n-3\n99\n-3\n100\n-3\n101\n-3\n102\n-3\n103\n-3\n104\n-3\n105\n-3\n106\n-3\n107\n-3\n108\n-3\n109\n-3\n110\n-3\n111\n-3\n112\n-3\n113\n-3\n114\n-3\n115\n-3\n116\n-3\n117\n-3\n118\n-3\n119\n-3\n120\n-3\n121\n-3\n122\n-3\n123\n-3\n124\n-3\n125\n-3\n126\n-3\n127\n-3\n128\n-3\n129\n-3\n130\n-3\n131\n-3\n132\n-3\n133\n-3\n134\n-3\n135\n-3\n136\n-3\n137\n-3\n138\n-3\n139\n-3\n140\n-3\n141\n-3\n142\n-3\n143\n-3\n144\n-3\n145\n-3\n146\n-3\n147\n-3\n148\n-3\n149\n-3\n150\n-3\n151\n-3\n152\n-3\n153\n-3\n154\n-3\n155\n-3\n156\n-3\n157\n-3\n158\n-3\n159\n-3\n160\n-3\n161\n-3\n162\n-3\n163\n-3\n164\n-3\n165\n-3\n166\n-3\n167\n-3\n168\n-3\n169\n-3\n170\n-3\n171\n-3\n172\n-3\n173\n-3\n174\n-3\n175\n-3\n176\n-3\n177\n-3\n178\n-3\n179\n-3\n180\n-3\n181\n-3\n182\n-3\n183\n-3\n184\n-3\n185\n-3\n186\n-3\n187\n-3\n188\n-3\n189\n-3\n190\n-3\n191\n-3\n192\n-3\n193\n-3\n194\n-3\n195\n-3\n196\n-3\n197\n-3\n198\n-3\nDONE\n");
}

// #8773: a closure local passed to a nullable function-typed parameter that the callee invokes as `f!(...)` (§28.9, §28.14). Literal repro of #8773, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (100 allocations over 200 iterations).
static const char* k_flip_8773_closure_local_passed_to_nullable_function_parameter_is_released = R"BZL(
module M;
public class C
  public static method Run(f: ((int, int) -> int)?, i: int): int
    if f = null then return -1; end if;
    return f!(2 * i, 1);
  end Run;
  public static method Main(): int
    var total := 0;
    for var i in 0..<100 do
      var g: (int, int) -> int := lambda(x: int, y: int) => x - y;
      total := total + C.Run(g, i);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8773_closure_local_passed_to_nullable_function_parameter_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8773_closure_local_passed_to_nullable_function_parameter_is_released), "9800\n");
}

// #8856: assigning a lambda to a NULLABLE function-typed parameter leaks the replacement closure (§28.9, §28.14). Literal repro of #8856, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (100 allocations over 200 iterations).
static const char* k_flip_8856_lambda_assigned_to_nullable_function_binding_releases_the_displaced_closure = R"BZL(
module T;
public class H
  public v: int;
  public method Run(f: (() -> int)?)
    f := lambda() => 9;
    v := f!();
  end;
end;
public static class Program
  public static method Main(args: Array<string>): int
    var i := 0; var tot := 0;
    using var h := new H();
    while i < 50 do
      h.Run(lambda() => 2);
      tot := tot + h.v;
      i := i + 1;
    end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8856_lambda_assigned_to_nullable_function_binding_releases_the_displaced_closure_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8856_lambda_assigned_to_nullable_function_binding_releases_the_displaced_closure), "450");
}

// #8907: a closure local passed through a function value whose parameter is `scoped` (§28.14, §28.9). Literal repro of #8907, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_8907_closure_local_passed_through_scoped_parameter_of_a_function_value_is_released = R"BZL(
module M;
import System;
class C
  public static method Run(): int
    var k := lambda() => 3;
    var h := lambda(scoped g: () -> int) => g();
    return h(k);
  end Run;
  public static method Main(): int
    var s := 0;
    for var i in 0..<200 do
      s := s + Run();
    end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8907_closure_local_passed_through_scoped_parameter_of_a_function_value_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8907_closure_local_passed_through_scoped_parameter_of_a_function_value_is_released), "600\n");
}

// #8911: an async lambda's call-bounded closure parameter is invoked after it was freed (§28.9, §30.1, §28.14). Literal repro of #8911, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: heap-use-after-free.
static const char* k_flip_8911_async_lambda_call_bounded_closure_parameter_outlives_the_call = R"BZL(
module M;
class C
  public static async method Main(): Task<int>
    var a := 0;
    for var k in 0..<200 do
      var f := async lambda(h: (int) -> int): Task<int> => do
        await Task.Delay(0);
        return h(1);
      end;
      a := a + await f(lambda(v: int): int => v * 2);
    end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8911_async_lambda_call_bounded_closure_parameter_outlives_the_call_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8911_async_lambda_call_bounded_closure_parameter_outlives_the_call), "400\n");
}

// #8927: a lambda LITERAL passed to a class-level generic method's `Object` parameter (§28.9, §8.1). Literal repro of #8927, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_8927_lambda_literal_passed_to_object_parameter_of_generic_class_method_is_released = R"BZL(
module M;
import System;
public class Keep<T>
  public constructor() end constructor;
  public method Put(o: Object) end Put;
end Keep;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      var k := new Keep<Object>();
      k.Put(lambda() => 3);
    end for;
    Console.WriteLine("ran");
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_8927_lambda_literal_passed_to_object_parameter_of_generic_class_method_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_8927_lambda_literal_passed_to_object_parameter_of_generic_class_method_is_released), "ran\n");
}

// #9018: a function-typed local of a LAMBDA body that a nested lambda reassigns, with the capturer escaping (§28.9, §27.5). Literal repro of #9018, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: ASan/runtime abort (refcount over-release).
static const char* k_flip_9018_function_local_reassigned_by_nested_lambda_in_lambda_body_is_released_once = R"BZL(
module M; import System;
class C
  public static method Make(n: int): () -> int
    var outer := lambda(): () -> int => do
      var f := lambda(): int => n;
      var g := lambda(): int => do f := lambda(): int => n + 1; return f(); end;
      return g;
    end;
    return outer();
  end Make;
  public static method Run(n: int): int
    var g := C.Make(n);
    return g() + g();
  end Run;
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do total := total + Run(j); end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9018_function_local_reassigned_by_nested_lambda_in_lambda_body_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9018_function_local_reassigned_by_nested_lambda_in_lambda_body_is_released_once), "40200\n");
}

// #9037: a closure local passed to a callee that captures its call-bounded formal in a closure whose binding local is ALIASED (§28.14, §28.9). Literal repro of #9037, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_flip_9037_closure_local_captured_by_aliased_binding_local_is_released = R"BZL(
module M;
import System;
class C
  public static method Id(g: () -> int): int
    return g();
  end Id;
  public static method FwdL(g: () -> int): int
    var h := lambda() => C.Id(g);
    var j := h;
    return j();
  end FwdL;
  public static method Run(): int
    var m := 3;
    var k := lambda() => m;
    return C.FwdL(k);
  end Run;
  public static method Main(): int
    var s := 0;
    for var i in 0..<200 do
      s := s + Run();
    end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9037_closure_local_captured_by_aliased_binding_local_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9037_closure_local_captured_by_aliased_binding_local_is_released), "600\n");
}

// #9070: an ordinary local initialised from a §17.15 binding atom whose value is a function value (§17.15, §28.9). Literal repro of #9070, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9070_function_value_bound_by_binding_atom_into_ordinary_local_is_released = R"BZL(
module M;
public class C
  public static method Run(): int
    var f := (var g := lambda(): int => 42; g);
    return f();
  end Run;
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do total := total + C.Run(); end;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9070_function_value_bound_by_binding_atom_into_ordinary_local_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9070_function_value_bound_by_binding_atom_into_ordinary_local_is_released), "8400\n");
}

// #9080: a GENERIC method whose bare-`T` parameter is CAPTURED by a closure, `T` a function type (§14.1, §27.5, §28.9). Literal repro of #9080, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9080_generic_method_captured_bare_t_function_argument_is_released = R"BZL(
module P;
public class Program
  public static method M<T>(p: T): int
    var r := lambda(): int => do var y := p; return 1; end;
    return r();
  end M;
  public static method Run(): int
    var t := 0;
    for var j in 0..<200 do
      t := t + Program.M<() -> string>(lambda(): string => "k");
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9080_generic_method_captured_bare_t_function_argument_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9080_generic_method_captured_bare_t_function_argument_is_released), "200\n");
}

// #9081: an escaping closure's capture cell for a captured local closure (§28.9, §27.5). Literal repro of #9081, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9081_escaping_closure_capture_cell_of_captured_local_closure_is_reclaimed = R"BZL(
module P; public class K public readonly N: int; public constructor(n: int) N := n; end constructor; end K; public class Program public static method Use(p: K): () -> K var f := lambda() => p; var g := lambda() => f(); return lambda() => g(); end Use; public static method Main(): int var t := 0; for var j in 0..<200 do var s2 := new K(5); var r2 := Program.Use(s2)(); t := t + r2.N; end; Console.WriteLine(t); return 0; end Main; end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9081_escaping_closure_capture_cell_of_captured_local_closure_is_reclaimed_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9081_escaping_closure_capture_cell_of_captured_local_closure_is_reclaimed), "1000\n");
}

// #9090: an iterator FRAME's own reference on a function-typed parameter whose argument is a LOCAL (§29.3, §29.7, §28.9). Literal repro of #9090, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9090_iterator_frame_function_parameter_from_a_local_is_released = R"BZL(
module P;
public class Program
  public static method M(p: () -> string): IEnumerable<int>
    var r := lambda(): int => do var y := p; return 1; end;
    yield return r();
  end M;
  public static method Run(): int
    var t := 0;
    for var j in 0..<200 do
      var f: () -> string := lambda(): string => "k";
      for var n in Program.M(f) do t := t + n; end;
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9090_iterator_frame_function_parameter_from_a_local_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9090_iterator_frame_function_parameter_from_a_local_is_released), "200\n");
}

// #9095: the capture cell of a binding-atom CLAUSE captured by a LATER clause of the same atom (§17.15, §27.5, §28.9). Literal repro of #9095, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (800 allocations over 200 iterations).
static const char* k_flip_9095_binding_atom_clause_captured_by_a_later_clause_is_reclaimed = R"BZL(
module M;
public class C
  public static method Run(): int
    var x := (var g := lambda(): int => 5;
               var h := lambda(): int => g() + 1;   // h CAPTURES the clause g
               h() + g());
    return x;
  end Run;
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do total := total + C.Run(); end;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9095_binding_atom_clause_captured_by_a_later_clause_is_reclaimed_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9095_binding_atom_clause_captured_by_a_later_clause_is_reclaimed), "2200\n");
}

// #9111: a `ref` store into a FUNCTION-TYPED location (`Reset(ref g)`) (§22.3, §28.3 function-typed holders, §28.9). Literal repro of #9111, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9111_ref_store_into_function_typed_location_releases_new_and_displaced_closures = R"BZL(
module M;
import System;
public class Program
  public static method Reset(ref x: () -> int) x := lambda() => 9; end Reset;
  public static method Main(): int
    for var i in 0 ..< 200 do
      var g: () -> int := lambda() => 1;
      Reset(ref g);
      Console.WriteLine(g());
    end for;
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9111_ref_store_into_function_typed_location_releases_new_and_displaced_closures_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9111_ref_store_into_function_typed_location_releases_new_and_displaced_closures), "9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n9\n");
}

// #9135: a lambda INDEX argument of a user indexer whose call throws (§28.9, §31.1). Literal repro of #9135, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (401 allocations over 200 iterations).
static const char* k_flip_9135_lambda_index_argument_is_released_when_the_indexer_throws = R"BZL(
module M;
import System;
public class Fl
  public Tag: int;
  public virtual property [q: () -> int]: int => q() + Tag;
  public method Boom(): int
    throw new Exception("boom");
  end Boom;
  public constructor() Tag := 5; end constructor;
end Fl;
public class Program
  public static method Main(): int
    var t := 0;
    var fl := new Fl();
    for var j in 0..<200 do
      try
        t := t + fl[lambda() => fl.Boom()];
      catch e: Exception =>
        t := t + 1;
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9135_lambda_index_argument_is_released_when_the_indexer_throws_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9135_lambda_index_argument_is_released_when_the_indexer_throws), "200\n");
}

// #9144: a closure local passed BY VALUE to a method that ASSIGNS to its parameter (`p := lambda() => 99`): the callee discharges its own +1 and the caller's local must keep and finally release its closure (§28.9, §28.3.8 function-typed holders). The issue's repro with the WHOLE Main body looped 200x (the one-shot repro leaks nondeterministically under LSan; review rev-c02-9543-tests2 F2). The prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9144_closure_local_passed_by_value_to_method_that_assigns_to_its_parameter_is_released = R"BZL(
module M;
import System;
public class Program
  public static method Reassign(p: () -> int): int
    p := lambda() => 99;      // the callee DISCHARGES its own +1 (release-old)
    return 0;
  end Reassign;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var h: () -> int := lambda() => 1;
      Program.Reassign(h);      // the CALLER's local: its +1 is never released
      t := t + h();             // must still read the caller's closure
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9144_closure_local_passed_by_value_to_method_that_assigns_to_its_parameter_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9144_closure_local_passed_by_value_to_method_that_assigns_to_its_parameter_is_released), "200\n");
}

// #9326: a closure over a `scoped` formal, added to a `using var` EventSource local of the same method (§28.14, §28.9, §27.5). Literal repro of #9326, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: heap-use-after-free.
static const char* k_flip_9326_closure_over_scoped_formal_added_to_using_event_source_is_not_read_after_free = R"BZL(
module P;
public class Counter2
  private _n: int := 0;
  public method Hit(t: double) => _n := _n + 1;
  public property N: int => _n;
end Counter2;
public class Hub
  public method On(scoped handler: (double) -> ())
    using var src := new EventSource<double>();
    src.Add(lambda(t: double) => handler(t));
    src.Raise(1.0);
  end On;
end Hub;
public class Program
  public static method Main()
    using var c := new Counter2();
    using var hub := new Hub();
    hub.On(lambda(t) => c.Hit(t));
    Console.WriteLine(c.N);
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9326_closure_over_scoped_formal_added_to_using_event_source_is_not_read_after_free_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9326_closure_over_scoped_formal_added_to_using_event_source_is_not_read_after_free), "1\n");
}

// #9356: a lambda LITERAL passed to a generic method that stores it into the callee's `Array<U>` parameter, `U` a function type (§28.11, §28.9). The program's `return total;` became `return 0;` so the exit code stays 0. Literal repro of #9356, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (198 allocations over 200 iterations).
static const char* k_flip_9356_lambda_literal_passed_to_generic_method_storing_into_array_parameter_is_released = R"BZL(
module Conf;
class H
  public static method AddTo<U>(l: Array<U>, x: U): int
    l.Add(x);
    return 1;
  end AddTo;
end H;
class Program
  public static method Main(): int
    var keep := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + H.AddTo<() -> int>(keep, lambda () => 42);
      i := i + 1;
    end while;
    var s := 0;
    for var g in keep do
      s := s + g();
    end for;
    Console.WriteLine($"{s}");
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9356_lambda_literal_passed_to_generic_method_storing_into_array_parameter_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9356_lambda_literal_passed_to_generic_method_storing_into_array_parameter_is_released), "8400\n");
}

// #9536: a closure local passed to a generic bare-`T` formal that the callee RETURNS (§28.3, §28.9). Literal repro of #9536, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (399 allocations over 200 iterations).
static const char* k_flip_9536_closure_local_passed_to_generic_bare_t_formal_that_the_callee_returns_is_released = R"BZL(
module P;
import System;
public class G
  public static method CallOnly<T>(x: T, f: (T) -> int): T
    return x;
  end CallOnly;
end G;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      do
        var h: () -> int := lambda() => 2;
        var r := G.CallOnly(h, lambda(g: () -> int) => g());
        acc := acc + r();
      end;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9536_closure_local_passed_to_generic_bare_t_formal_that_the_callee_returns_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9536_closure_local_passed_to_generic_bare_t_formal_that_the_callee_returns_is_released), "400\n");
}

// #9547: an AWAITED closure (`C.Take(await C.MkA())`) passed as a call argument (§28.9, §28.14, §30.1). Literal repro of #9547, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9547_awaited_closure_passed_as_call_argument_is_released = R"BZL(
module M;
import System;
import System.Threading.Tasks;

public class C
  public static method Take(f: (int) -> int): int
    return f(1);
  end Take;

  public static async method MkA(): Task<(int) -> int>
    return lambda(x: int) => x * 7;
  end MkA;

  public static async method Run(): Task<int>
    var t := 0;
    var i := 0;
    while i < 200 do
      t := t + C.Take(await C.MkA());
      i := i + 1;
    end while;
    return t;
  end Run;

  public static async method Main(): Task<int>
    var total := await C.Run();
    Console.WriteLine("total=" + total.ToString());
    return 0;
  end Main;
end C;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9547_awaited_closure_passed_as_call_argument_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9547_awaited_closure_passed_as_call_argument_is_released), "total=1400\n");
}

// #9559: two closure locals through ONE bare-`T` call (`z := x; z := y`) (§28.9, §14.1). Literal repro of #9559, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (399 allocations over 200 iterations).
static const char* k_flip_9559_two_closure_locals_through_one_bare_t_call_are_released = R"BZL(
module P;
import System;
import System.Collections;
public class G
  public static method CallOnly<T>(x: T, y: T, f: (T) -> int): int
    var z := x;
    z := y;
    return f(z) + f(x);
  end CallOnly;
end G;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      do
        var h: () -> int := lambda() => 2;
        var h2: () -> int := lambda() => 3;
        acc := acc + G.CallOnly(h, h2, lambda(g: () -> int) => g());
      end;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9559_two_closure_locals_through_one_bare_t_call_are_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9559_two_closure_locals_through_one_bare_t_call_are_released), "1000\n");
}

// #9573: a `??` join whose arms MIX a +1 PRODUCER (a method reference) with a BORROWED read (§7.7, §28.3.4, §28.9). Literal repro of #9573, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9573_null_coalescing_join_of_method_reference_and_borrowed_read_is_released = R"BZL(
module M;
public class Program
  static method P(i: int): int => i;
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      var g: ((int) -> int)? := null;
      var r: ((int) -> int)? := g ?? G;
      if r = null then c := c + 1; end if;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9573_null_coalescing_join_of_method_reference_and_borrowed_read_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9573_null_coalescing_join_of_method_reference_and_borrowed_read_is_released), "0\n");
}

// #9574: a `!`-wrapped +1 PRODUCER (a method reference `P!`) bound to a local (§28.3.4, §27.6, §28.9). Literal repro of #9574, the prototype (r43-proto-9543) turns it clean under the step-1 flip. RED on base: LeakSanitizer (200 allocations over 200 iterations).
static const char* k_flip_9574_bang_wrapped_method_reference_bound_to_local_is_released = R"BZL(
module M;
public class Program
  static method P(i: int): int => i;
  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      var r: ((int) -> int)? := P!;
      if r = null then c := c + 1; end if;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_flip_9543,
           flip_9574_bang_wrapped_method_reference_bound_to_local_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_flip_9574_bang_wrapped_method_reference_bound_to_local_is_released), "0\n");
}
