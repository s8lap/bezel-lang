// Regression test for issue #10118 — a NULLABLE function-typed local
// initialised from `null` and ASSIGNED a function value read from a field
// (directly, or through an owned alias local of an inner scope) took no
// reference of its own.
//
// THE RULE. §28.9 (v0.361): a function value is runtime-managed and lives
// until its last holder lets go; every holder gives back exactly the
// reference it took. §6.6 (v0.361): `x ??= e` is an assignment. §28.3
// (v0.361): a function value read from a field or a local LENDS — the
// holder keeps its reference, so a local that keeps the value must take its
// own.
//
// THE DEFECT. The `null`-initialised nullable local was admitted to the
// owned-alias classification only when some assignment gave it an `Array`
// element read, a +1 producer, or an `out` fill. A field or local read was
// a plain store, so overwriting the field (or the inner alias's scope-end
// release) freed the closure the local still named: heap-use-after-free.
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer), each loop 200x: no
// sanitizer report (no leak, no UAF) and the exact output.
//
// per §28.9, §28.3, §6.6, v0.361 (issue #10118)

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

BEZEL_TEST(nullable_fn_local_null_init_borrow_assign_10118,
           issue_repro_null_init_assign_from_field_spec_28_9) {
    const std::string src = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      var g: Fn? := null;
      g := hb.cb;
      hb.cb := lambda() => 0;
      t := t + g!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "20100\n");
}

BEZEL_TEST(nullable_fn_local_null_init_borrow_assign_10118,
           inner_scope_alias_assign_spec_28_9) {
    const std::string src = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      var g: Fn? := null; do var a := hb.cb; g := a; end;
      hb.cb := lambda() => 0; t := t + g!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "20100\n");
}

BEZEL_TEST(nullable_fn_local_null_init_borrow_assign_10118,
           coalesce_assign_from_field_spec_6_6) {
    const std::string src = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      var g: Fn? := null; g ??= hb.cb;
      hb.cb := lambda() => 0; t := t + g!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "20100\n");
}

BEZEL_TEST(nullable_fn_local_null_init_borrow_assign_10118,
           captured_local_assign_from_field_spec_27_5) {
    const std::string src = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      var g: Fn? := null;
      var h := lambda() => g!();
      g := hb.cb;
      hb.cb := lambda() => 0; t := t + h();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "20100\n");
}
