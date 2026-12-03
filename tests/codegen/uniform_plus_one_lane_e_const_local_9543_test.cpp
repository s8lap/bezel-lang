// #9543 lane E (R44 `uniform-plus-one`): the §21.1 runtime-`const` twins of lane E's
// traced-local rows (tests/codegen/uniform_plus_one_lane_e_record_with_choice_9543_test.cpp).
//
// THE RULE. §21.1 (v0.361), *Runtime const locals*: the initializer of a runtime
// `const` must not be an owned production, and "Admitted: value-typed expressions
// (records included ...)". So `const r := new R(lambda() => k, 1);` binds the same
// record value a `var` would, and §28.9 (v0.361), *Runtime-managed types*, applies to
// the function value in it unchanged: it stays callable while a holder holds it and
// is released exactly once when the last holder lets go. Lane E traced only `var`
// locals (`Emitter::laneETracedLocalOf` cast the symbol's declaration to
// `ast::LocalDecl`), so the `const` spelling fell back to the base: a leak, or the
// base use-after-free for a borrowed `with` value.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations so a
// leak fires. FRESH rows: the lambda returns k, k = 0..199: sum = 19900. BORROWED
// rows: H(k) holds `lambda() => k + 1`: sum = 20100. Every row is RED on r30-c1.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// S32 const twin: `const r := new R(lambda() => k, 1); return r;` (the `var` spelling is lane E's record_local_returned row). A §21.1 runtime `const` binds a record value like a `var`, so the caller's local must release the lambda.
static const char* k_const_local_returned_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    const r := new R(lambda() => k, 1);
    return r;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_const_local_9543,
           const_local_returned_fresh_function_value_is_released_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_local_returned_fresh_function_value_is_released), "19900\n");
}

// S32 const twin: `const r := new R(lambda); const r2 := r; return r2;` (a record copy between two runtime `const` locals).
static const char* k_const_local_copied_into_const_then_returned_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    const r := new R(lambda() => k, 1);
    const r2 := r;
    return r2;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_const_local_9543,
           const_local_copied_into_const_then_returned_fresh_function_value_is_released_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_local_copied_into_const_then_returned_fresh_function_value_is_released), "19900\n");
}

// S33 const twin: `const r := new R(lambda() => 0, 1); return r with (f := h.cb);` stores a BORROWED function value; the `with` source is a runtime `const`.
static const char* k_const_local_with_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    var h := new H(k);
    const r := new R(lambda() => 0, 1);
    return r with (f := h.cb);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_const_local_9543,
           const_local_with_borrowed_function_value_stays_callable_after_its_holder_dies_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_local_with_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S33 const twin: `const r := new R(lambda() => 0, 1); return r with (f := lambda() => k);` (the replaced lambda of the `const` source and the new one must each be released once).
static const char* k_const_local_with_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    const r := new R(lambda() => 0, 1);
    return r with (f := lambda() => k);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_const_local_9543,
           const_local_with_fresh_function_value_is_released_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_local_with_fresh_function_value_is_released), "19900\n");
}
