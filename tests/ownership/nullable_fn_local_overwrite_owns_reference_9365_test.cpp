// Regression test for issue #9365 — the OVERWRITE of a NULLABLE
// function-typed local was a plain store, so the slot ended up holding a
// value its scope-end release does not own.
//
// THE RULE. §28.9 (v0.360): a function value is runtime-managed and lives
// until its LAST holder lets go; every holder gives back exactly the
// reference it took. §6.6 (v0.360): `x ??= e` assigns `e` only when `x`'s
// current value is null — the compound form is an assignment, not a
// read-modify-write, so the value it stores is one the target owns.
//
// THE DEFECT. `lowerClosureLocalReassign` (src/codegen/LlvmBackend_Setup.cpp)
// — the helper that overwrites a closure-typed local slot with
// retain-new / release-old — BAILED on a nullable function type unless the
// local was one of #9327's `:=`-assigned owned aliases:
//
//     if (tt->nullable && !ownedNullableAliasTarget(target)) return false;
//
// So the overwrite of every other nullable function-typed local was a plain
// store: the slot's own reference (the producer's, transferred at the bind)
// was replaced by the SOURCE's, and the scope-end release — which IS armed
// for such a local — then spent the SOURCE's reference.
//
//   (a) the compound `??=` from an `Array` element read: the compound store
//       is a plain store too (the `string?` local's twin retains there; the
//       closure one did not), so the slot held the array's element with no
//       reference of its own — `arr.Clear()` freed it and the slot still
//       named it: a heap-use-after-free.
//
//   (b) a nullable local INITIALISED from a lambda (a producer, released at
//       scope end) and then assigned `:=` from an `Array` element read: the
//       plain store replaced the producer's reference with the array's, and
//       the scope-end release spent the array's — "fatal: refcount
//       over-release (closure)".
//
// THE FIX. The nullable function type is not a different kind of thing: a
// nullable function-typed local whose slot owns a reference to its value
// (closureLocalSlotOwnsRef — a producer-initialized local, an owned alias,
// the assigned spelling and a no-initializer typed local the body assigns)
// takes a reference for every value stored into it and gives the displaced
// one back, exactly as the non-nullable closure local's does. The compound
// `??=` store takes a reference too (the closure twin of the `string?`
// local's retain), and the compound-assignment exclusion that kept such a
// local out of the owned-alias admission is gone, so the bind, the compound
// store and the scope end agree on who owns the value.
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer);
// each loop runs 200x so a leak or a use-after-free cannot hide under
// sanitizer noise, and each row asserts the program's own output.
//
// per §28.9, §6.6, §27.5, v0.360 (issue #9365)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing and AddressSanitizer did not fire.
void assertNoSanitizerReport(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row), it exited normally with the exact expected output, and neither
// sanitizer fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoSanitizerReport(r);
}

}  // namespace

// ROW 1 — the ISSUE'S OWN SHAPE (a): the compound `??=` from an `Array`
// element read.
//
// `arr[0]` is null, so the `??=` fires and stores the second element; the
// element is 2, so the loop adds 2 per iteration: 400 over 200.
//
// RED on the base: heap-use-after-free — `arr.Clear()` released the
// element the local still named (the free came from `bz_closure_release`).
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           issue_repro_coalesce_assign_survives_clear_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(null);
      arr.Add(lambda() => 2);
      var g := arr[0];
      g ??= arr[1];
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "400\n");
}

// ROW 2 — the ISSUE'S OWN SHAPE (b): a nullable local INITIALISED from a
// lambda (a producer) and then assigned `:=` from an `Array` element read.
//
// The producer reads 1 and the array's element reads 2: 3 per iteration and
// 600 over 200.
//
// RED on the base: "bezel: fatal: refcount over-release (closure) — two
// releases for one reference; terminating per §28.9" (the scope-end release
// spent the ARRAY's reference, which the array released again).
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           issue_repro_init_lambda_then_array_element_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      var g: (() -> int)? := lambda() => 1;
      acc := acc + g!();
      g := arr[0];
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "600\n");
}

// ROW 3 — the NO-INITIALIZER spelling of the same overwrite: `var g: (() ->
// int)?;` (the slot starts null, owning nothing) and then `g := arr[0];`.
//
// The local's scope-end release is armed (the no-init typed local is a
// candidate), so the slot must own exactly one reference to what it holds:
// the element is 2, so the loop adds 2 per iteration: 400 over 200.
//
// RED on the base: the plain store left the slot naming the array's element
// with no reference of its own, and the scope-end release spent the array's
// — "fatal: refcount over-release (closure)".
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           no_init_nullable_local_survives_clear_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      var g: (() -> int)?;
      g := arr[0];
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "400\n");
}

// ROW 4 — the NON-NULLABLE TWIN of row 2, and this suite's named boundary
// control (lane contract §7: a corpus case cannot express the ASan /
// LeakSanitizer leg over 200 iterations).
//
// The non-nullable local has taken the retain-new / release-old discipline
// since #4174, and the fix must not change it: the producer reads 1 and the
// array's element reads 2: 3 per iteration and 600 over 200.
//
// GREEN on the base (the non-nullable path was already correct) — kept as
// the control because it is RED under the plausible wrong fixes the commit
// body names: an over-eager retain (the producer's +1 retained as well as
// transferred — 40 bytes leaked per iteration) or an unconditional
// release-old (the producer's reference released twice — "fatal: refcount
// over-release (closure)").
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           nonnullable_twin_overwrite_stays_balanced_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<() -> int> := new Array<() -> int>();
      arr.Add(lambda() => 2);
      var g: () -> int := lambda() => 1;
      acc := acc + g();
      g := arr[0];
      acc := acc + g();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "600\n");
}

// ---------------------------------------------------------------------------
// fix-forward #9365 — the overwrite of the SOURCE of a nullable alias.
//
// `var t := g;` over a nullable function-typed `g` binds an alias. With the
// fix above, the overwrite `g := …` releases the value `g` held; on
// r30-c1 + 15f62eb56 the alias took no reference of its own (the #8588
// shape: the #9327 nullable owned-alias arm admitted only an `Array` element
// read and a `case` join, not a bare local read), so the release freed the
// value `t` still named. §28.9 (v0.360): a function value lives until its
// LAST holder lets go; §27.2 (v0.360): the alias is a holder like any other
// local. The fix-forward makes the nullable alias bind take its own
// reference (as the non-nullable alias's bind has since #8440), so each of
// `g` and `t` gives back exactly the reference it took.
// ---------------------------------------------------------------------------

// ROW 5 — a SWAP through a nullable temporary, and this suite's second named
// boundary control (lane contract §7: the ASan leg over 200 iterations is
// not expressible as a corpus case).
//
// After the swap `g` holds the second lambda (2) and `k` the first (1): 21
// per iteration and 4200 over 200.
//
// GREEN on r30-c1 (every overwrite was a plain store, and nothing was
// released early). RED on r30-c1 + 15f62eb56: heap-use-after-free — `g := k`
// released the first lambda, which `t` (and then `k`) still named.
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           swap_through_nullable_alias_stays_live_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := lambda() => 1;
      var k: (() -> int)? := lambda() => 2;
      var t := g;
      g := k;
      k := t;
      acc := acc + g!() * 10 + k!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "4200\n");
}

// ROW 6 — the alias's source OVERWRITTEN with a fresh lambda; the alias is
// called afterwards.
//
// The alias reads 1 and the new value 5: 6 per iteration and 1200 over 200.
//
// RED on r30-c1: LeakSanitizer (the first lambda's reference was never given
// back — 12800 bytes over 200). RED on r30-c1 + 15f62eb56:
// heap-use-after-free (the overwrite released the value `t` still named).
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           alias_survives_source_overwrite_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := lambda() => 1;
      var t := g;
      g := lambda() => 5;
      acc := acc + t!() + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "1200\n");
}

// ROW 7 — the alias's source overwritten with `null`.
//
// The alias reads 1: 200 over 200.
//
// RED on r30-c1: LeakSanitizer (12800 bytes over 200). RED on r30-c1 +
// 15f62eb56: heap-use-after-free (`g := null` released the value `t` still
// named).
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           alias_survives_source_set_to_null_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := lambda() => 1;
      var t := g;
      g := null;
      acc := acc + t!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "200\n");
}

// ROW 8 — ISSUE #8588'S OWN REPRO: a TYPED nullable alias
// (`var cmp: ((int, int) -> int)? := g;`) of a NON-nullable source that is
// overwritten on even iterations.
//
// Expected (issue #8588): 201 lines — `-4` on even iterations (`-1` + `-3`),
// `2` on odd ones (`-1` + `3`) — then `DONE`, and no sanitizer report.
//
// RED on r30-c1 and on r30-c1 + 15f62eb56: LeakSanitizer (19200 bytes over
// 200: the source's value was never given back once the overwrite kept it
// for the reference-less alias). The issue's own heap-use-after-free face
// was already gone on r30-c1.
BEZEL_TEST(nullable_fn_local_overwrite_owns_reference_9365,
           issue_8588_typed_nullable_alias_of_reassigned_source_spec_28_9) {
    const std::string src = R"BZL(
module M;
public class C
  public static method Main(): int
    for var i in 0..<200 do
      var g: (int, int) -> int := lambda(x: int, y: int) => x - y;
      var cmp: ((int, int) -> int)? := g;
      if i mod 2 = 0 then
        g := lambda(x: int, y: int) => y - x;
      end if;
      if cmp <> null then
        Console.WriteLine(cmp!(1, 2) + g(4, 1));
      end if;
    end for;
    Console.WriteLine("DONE");
    return 0;
  end Main;
end C;
)BZL";
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += (i % 2 == 0) ? "-4\n" : "2\n";
    expected += "DONE\n";
    expectClean(runAotChecked(src), expected);
}
