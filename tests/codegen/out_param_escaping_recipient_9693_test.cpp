// Codegen — issue #9693: after fix #9551 the callee's store through a
// function-typed `out` formal takes the slot's own reference
// (`closureRefParamStoreDisciplineFires`). Some caller recipients never gave
// that reference back: a NULLABLE formal's recipient, and an `out var`
// recipient that ESCAPES by a return or by an alias.
//
// THE RULE.
//   §22.3 (v0.360), *`out` is copy-out-on-normal-return*: the value the
//     callee leaves in the formal is the one the caller's location holds.
//   §28.3 (v0.360): the holders include "a location reached through a `ref`
//     or `out` parameter".
//   §28.9 (v0.360), *Runtime-managed types*: every reference to a function
//     value is given back exactly once.
//
// THE DEFECT, MEASURED on r30-c1 (69cb5b745), `bezelc --sanitize=address`,
// 200 iterations: every row below leaks (16800 B / 600 allocations for the
// issue's A, B and C; 84 B / 3 allocations, the last pass's value, for D).
//
// THE FIX.
//   - The caller's `outArgSlotOwns` admits a nullable function-typed formal,
//     the same one the callee's `closureRefParamOwnRulesAllow` admits (A, and
//     a nullable `null`-initialised local an `out` argument fills, B).
//   - The recipient's escape walk asks the KEPT question — "can a value of
//     it be kept by a site that takes no reference of its own?" — so a bind
//     or assignment into a closure local that takes its own reference does
//     not block the recipient's release (D).
//   - A bare `return f;` from a synchronous body whose declared return type
//     is a function type mints the caller's reference, so the recipient keeps
//     its own scope-end release on that edge (C).
//
// THE ROWS (oracle: `runAotChecked`). Each is RED on r30-c1 (a leak) and
// GREEN, leak-free, with the fix:
//   1. A. the issue's shape A: a NULLABLE function-typed `out` formal filled into `out var f`;
//   2. B. the issue's shape B: the same into a nullable local `var g: (() -> int)? := null; NBorrow(out g, b);`;
//   3. A, refilled: `NBorrow(out var f, b); NFresh(out f);`;
//   4. B, then aliased into another nullable local (`h := g;`);
//   5. C. the issue's shape C: `Borrow(out var f, src); return f;`;
//   6. C under a NULLABLE declared return type;
//   7. C on one path only (`if k mod 2 = 0 then return f; end if; return lambda() => 5;`);
//   8. C through a `try … finally`;
//   9. C from a block-bodied lambda whose declared return is a function type;
//  10. C over a fresh fill (`Fresh(out var f); return f;`);
//  11. D. the issue's shape D: `g := f;`;
//  12. D, the bind spelling `var g := f;`;
//  13. D, the alias then stored into an `Array` and called after the loop;
//  14. the recipient stored into a field (`h.F := f;`);
//  15. D then the alias returned (`g := f; return g;`);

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

const char* kHeader = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method BorrowRep(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end BorrowRep;
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method NBorrow(out x: (() -> int)?, src: Hold) x := src.F; end NBorrow;
  public static method NFresh(out x: (() -> int)?) x := lambda() => 7; end NFresh;
)BZL";

std::string prog(const char* body) {
    return std::string(kHeader) + body + "end Program;\n";
}

const char* kNullableFormalIntoOutVar = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); NBorrow(out var f, b); if f <> null then sum := sum + f(); end if;
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kNullableFormalIntoNullableLocal = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g: (() -> int)? := null; NBorrow(out g, b); if g <> null then sum := sum + g(); end if;
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kNullableRefill = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); NBorrow(out var f, b); NFresh(out f); if f <> null then sum := sum + f!(); end if;
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kNullableLocalAliased = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g: (() -> int)? := null; NBorrow(out g, b); var h: (() -> int)? := null; h := g; b.F := lambda() => 4; if h <> null then sum := sum + h!(); end if;
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturned = R"BZL(
  public static method GetB(src: Hold): () -> int Borrow(out var f, src); return f; end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturnedNullableReturnType = R"BZL(
  public static method GetB(src: Hold): (() -> int)? Borrow(out var f, src); return f; end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b); if g <> null then sum := sum + g!() + b.F(); end if;
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturnedOnOnePath = R"BZL(
  public static method GetB(src: Hold, k: int): () -> int Borrow(out var f, src); if k mod 2 = 0 then return f; end if; return lambda() => 5; end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b, i); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturnedThroughFinally = R"BZL(
  public static method GetB(src: Hold): () -> int
    try
      Borrow(out var f, src); return f;
    finally
      Console.Write("");
    end try;
  end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturnedFromBlockLambda = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var mk := lambda(): () -> int => do Borrow(out var f, b); return f; end;
      var g := mk(); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kReturnedFreshFill = R"BZL(
  public static method GetB(src: Hold): () -> int Fresh(out var f); return f; end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kAssignedIntoLocal = R"BZL(

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := lambda() => 0; Borrow(out var f, b); g := f; sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kBoundIntoLocal = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); Borrow(out var f, b); var g := f; sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kBoundAliasStoredInArray = R"BZL(
  public static method Main(): int
    var sum := 0;
    var fs := new Array<() -> int>();
    for var i in 0 ..< 200 do
      var b := new Hold(2); BorrowRep(out var f, b); var g := f; fs.Add(g); sum := sum + b.F();
    end for;
    for var k in fs do sum := sum + k(); end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kStoredIntoField = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var h := new Hold(3); Borrow(out var f, b); h.F := f; sum := sum + h.F() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

const char* kAssignedThenReturned = R"BZL(
  public static method GetB(src: Hold): () -> int Borrow(out var f, src); var g := lambda() => 0; g := f; return g; end GetB;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var g := GetB(b); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
)BZL";

}  // namespace

// Row 1. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           nullable_formal_into_out_var_gives_the_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNullableFormalIntoOutVar)), "400\n");
}

// Row 2. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           nullable_formal_into_nullable_local_gives_the_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNullableFormalIntoNullableLocal)), "400\n");
}

// Row 3. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           nullable_out_var_refilled_by_out_gives_each_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNullableRefill)), "1400\n");
}

// Row 4. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           nullable_out_filled_local_aliased_into_nullable_local_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNullableLocalAliased)), "400\n");
}

// Row 5. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           returned_out_var_gives_its_own_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturned)), "800\n");
}

// Row 6. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           returned_out_var_under_nullable_return_type_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturnedNullableReturnType)), "800\n");
}

// Row 7. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_returned_on_one_path_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturnedOnOnePath)), "1100\n");
}

// Row 8. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_returned_through_finally_spec_22_3_28_9_31_2) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturnedThroughFinally)), "800\n");
}

// Row 9. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_returned_from_block_lambda_spec_22_3_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturnedFromBlockLambda)), "800\n");
}

// Row 10. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           returned_out_var_of_fresh_fill_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReturnedFreshFill)), "1800\n");
}

// Row 11. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_assigned_into_local_gives_its_own_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kAssignedIntoLocal)), "800\n");
}

// Row 12. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_bound_into_new_local_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kBoundIntoLocal)), "800\n");
}

// Row 13. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_alias_stored_in_array_stays_callable_spec_22_3_28_9_28_11) {
    BEZEL_EXPECT_EQ(runOut(prog(kBoundAliasStoredInArray)), "2200\n");
}

// Row 14. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_stored_into_field_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kStoredIntoField)), "800\n");
}

// Row 15. On r30-c1: leaks.
BEZEL_TEST(codegen_out_param_escaping_recipient_9693,
           out_var_assigned_into_local_then_local_returned_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kAssignedThenReturned)), "800\n");
}
