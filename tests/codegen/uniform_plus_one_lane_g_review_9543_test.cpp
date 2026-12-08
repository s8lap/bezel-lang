// #9543 lane G, review fix-forward (rev-g45 REJECT, R45 lane r45-c-laneG-ff1).
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is runtime-managed, so
// its closure object is released exactly once when its last holder lets go and stays callable
// while a holder holds it. §28.3.11 (v0.361), *Unbound owned temporaries*: a fresh producer's
// value that no slot binds lives to the end of its full expression; a slot an assignment
// (`:=`, `??=`) stores it into keeps it past that boundary, and gives it back once.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan): a row passes iff the program runs
// to exit code 0 with no sanitizer finding and prints the hand-derived total. Each loop runs
// 200 times so a per-call leak or over-release fires.
//
// Every row is RED on the lane G tip 510a26f99 (a heap-use-after-free, an abort or a leak)
// and GREEN with the fix-forward commit that adds it.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory error fired; a
// marker otherwise (a sanitizer abort produces no stdout).
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// `f ??= Mk(n)` on a by-value function parameter that a lambda captures: the cell is the slot, so the `??=` must take the
// statement temp. Reviewer probe b17. On 510a26f99: heap-use-after-free (the K8.1 boundary released the temp the cell
// still held). Total: sum over i<200 of UseP(null, i) = 2i and UseP(Mk(2), i) = 4: 2*19900 + 800 = 40600.
static const char* k_review_qq_on_a_captured_by_value_function_parameter_takes_the_new_value_once = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: (() -> int)?, n: int): int
    var h := lambda() => (if f = null then 0 else f!());
    f ??= Mk(n);
    return h() + f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do total := total + UseP(null, i) + UseP(Mk(2), i); end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           qq_on_a_captured_by_value_function_parameter_takes_the_new_value_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_qq_on_a_captured_by_value_function_parameter_takes_the_new_value_once), "40600\n");
}

// `f ??= g` on a by-value function parameter: the stored local's value must be retained, since the slot's reference is
// released at the parameter's scope end and `g` releases its own. Reviewer probe b13. On 510a26f99: abort (rc 134, a
// refcount over-release). Total: sum over i<200 of 2i, (4 + i) and 4: 39800 + 19900 + 1600 = 61300.
static const char* k_review_qq_on_an_assigned_by_value_function_parameter_from_a_local_is_released_once = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: (() -> int)?, n: int): int
    var g := Mk(n);
    f ??= g;
    return f!() + g();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + UseP(null, i);
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           qq_on_an_assigned_by_value_function_parameter_from_a_local_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_qq_on_an_assigned_by_value_function_parameter_from_a_local_is_released_once), "61300\n");
}

// The third spelling: the `??=` sits only inside a lambda, so the parameter is written through its capture cell, which
// holds a reference of its own, and is not an assigned frame slot. On 510a26f99: heap-use-after-free. Total: as the
// b17 row, 2*19900 + 800 = 40600.
static const char* k_review_qq_on_a_function_parameter_inside_a_lambda_only_is_released_once = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: (() -> int)?, n: int): int
    var h := lambda(): int => do f ??= Mk(n); return f!(); end;
    return h() + h();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do total := total + UseP(null, i) + UseP(Mk(2), i); end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           qq_on_a_function_parameter_inside_a_lambda_only_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_qq_on_a_function_parameter_inside_a_lambda_only_is_released_once), "40600\n");
}

// A lambda's own function parameter, captured by an inner lambda, then `??=`: a lambda body has no scope-end release for
// the assigned parameter, so its capture cell inherits the slot's reference. On 510a26f99: heap-use-after-free; with
// only the `??=` take, the cell leaked once per call. Total: sum over i<200 of 2i and 1 + 1 + 1: 39800 + 600 = 40400.
static const char* k_review_qq_on_a_captured_lambda_parameter_releases_its_capture_cell = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    var h := lambda(g: (() -> int)?, n: int) => do
      var c := lambda() => (if g = null then 0 else g!());
      g ??= Mk(n);
      return g!() + c();
    end;
    for var i in 0 ..< 200 do
      total := total + h(null, i);
      var k := Mk(1);
      total := total + h(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           qq_on_a_captured_lambda_parameter_releases_its_capture_cell_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_qq_on_a_captured_lambda_parameter_releases_its_capture_cell), "40400\n");
}

// A closure local stored into an `Array<Object>` and then reassigned: the array's object view keeps one reference and the
// local releases its own at the reassignment. Reviewer probe d8. On 510a26f99: LeakSanitizer (600 allocations; the
// call-site scan keep's reference and the store's relieved re-count were both kept). Total: sum over i<200 of i + 7:
// 19900 + 1400 = 21300.
static const char* k_review_reassigned_closure_local_added_to_an_object_array_is_released_once = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Box
  public o: Object;
  public constructor(x: Object) o := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var a := new Array<Object>();
      a.Add(f);
      f := Mk(7);
      total := total + (a[0] as Fn)!() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           reassigned_closure_local_added_to_an_object_array_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_reassigned_closure_local_added_to_an_object_array_is_released_once), "21300\n");
}

// The dictionary twin: a closure local stored as the `Object` value of a `Dictionary<int, Object>`, then reassigned. On
// 510a26f99: LeakSanitizer (600 allocations). Total: sum over i<200 of i + 7 = 21300.
static const char* k_review_reassigned_closure_local_added_as_an_object_dictionary_value_is_released_once = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<int, Object>();
      d.Add(1, f);
      f := Mk(7);
      total := total + (d[1] as Fn)!() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_review_9543,
           reassigned_closure_local_added_as_an_object_dictionary_value_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_review_reassigned_closure_local_added_as_an_object_dictionary_value_is_released_once), "21300\n");
}
