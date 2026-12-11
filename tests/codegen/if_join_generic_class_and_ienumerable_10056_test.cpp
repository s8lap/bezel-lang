// Regression test for issue #10056 -- an `if`-expression joining a user
// GENERIC CLASS with an `IEnumerable<int>`-typed value kept the class arm
// RAW, so the joined value mixed two representations and the `for`-in over
// it called the CLASS vtable's `eq` slot as `GetEnumerator` (an ASan SEGV).
//
// WHAT THE DOCUMENTS REQUIRE. Spec §20 (v0.361): "Both branches must have a
// common type. **The common type:** the common type of branch types A and B is
// whichever of the two the other implicitly converts into -- identical types
// trivially; §5.1 widening (including constant narrowing); non-nullable `T`
// into `T?`; a subtype into its base class or implemented interface (a §5.1
// reference conversion)." So the join of a user class and an
// `IEnumerable<int>`-typed value has the INTERFACE as its common type, and
// the class arm must be CONVERTED to that interface's view. Spec §29.2 /
// §29.11 (v0.361): the `IEnumerable<T>` view of a user class IS the §29.2
// vtable-backed wrapper -- the builtin `IEnumerable<T>` carries no itable
// dispatch slot, so the view and the class instance are DIFFERENT
// representations. Spec §28.2: every heap object is disposed exactly once.
//
// THE DEFECT (MEASURED on r30-c1). `lowerConditional` coerced each arm only
// NUMERICALLY (`coerceNumericToType`), so the join's PHI mixed the class
// arm's raw instance with the interface arm's §29.2 wrapper. The `for`-in
// over the joined value then read slot 4 (`GetEnumerator`) of the CLASS
// vtable -- [0]=td, [1]=itmap, [2]=Dispose, [3]=tostr, [4]=eq, [5]=hash --
// and called `eq` as `GetEnumerator`: an ASan SEGV (a READ of a high
// address). The sibling spelling (the arms swapped) SEGV'd the same way.
//
// THE FIX (`src/codegen/LlvmBackend_Exprs2.cpp`,
// `coerceJoinArmToCommonType`). Each arm is CONVERTED to the join's common
// type with the compiler's own §29.2 wrapper -- the same one the argument,
// local-decl and §5-drain faces use, so one protocol answers everywhere.
// The wrapper owns the enumerator it minted eagerly (§29.11), so its
// disposal is registered in the enclosing scope on a null-initialised slot
// that only the arm that ran fills (§28.3's producers row).
//
// Both rows are RED on the base (r30-c1): the program SEGVs under ASan, so
// the row's exit-code / stdout assertions never hold.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
// (Meaningful under the ASan leg -- `BEZEL_AOT_FORCE_SANITIZE=address`.)
void assertNoLeak(const bezel::test::JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ISSUE #10056's LITERAL REPRO (`j/a6_class_vs_iface_local.bzl`): a generic
// class (`Sub<int>`) joined with an `IEnumerable<int>` `using var` local
// (`Base<int>` seen through the interface), then iterated.
//
// Per (i, k): k = 0 takes the CLASS arm (`Sub<int>(1)` -- two elements of 1)
// and k = 1 takes the INTERFACE arm (`Base<int>(2)` -- two elements of 2):
// 2 + 4 = 6; 200 x 6 = 1200.
// Base: an ASan SEGV -- the joined value's `GetEnumerator` was the class
// vtable's `eq` slot.
BEZEL_TEST(codegen_if_join_generic_class_and_ienumerable_10056,
           class_arm_then_interface_arm_200x) {
    auto r = runAot(R"BZL(
module P;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Base<T>: IEnumerable<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Base;
public class Sub<T>: Base<T>
  public constructor(v: T) base(v); end constructor;
end Sub;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      for var k in 0..<2 do
        using var q: IEnumerable<int> := new Base<int>(2);
        using var w := new Sub<int>(1);
        var v := (if k = 0 then w else q);
        for var x in v do acc := acc + x; end;
      end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
    assertNoLeak(r);
}

// The SAME join with the arms SWAPPED (issue #10056's `j/a7_*.bzl`): the
// interface arm first, the class arm second. The conversion is per arm, so
// the order must not matter -- and on the base this spelling SEGV'd too (the
// class arm's raw instance reached the `for`-in whichever arm ran).
// Per (i, k): k = 0 takes the INTERFACE arm (4) and k = 1 the CLASS arm (2):
// 4 + 2 = 6; 200 x 6 = 1200.
BEZEL_TEST(codegen_if_join_generic_class_and_ienumerable_10056,
           interface_arm_then_class_arm_200x) {
    auto r = runAot(R"BZL(
module P;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Base<T>: IEnumerable<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Base;
public class Sub<T>: Base<T>
  public constructor(v: T) base(v); end constructor;
end Sub;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      for var k in 0..<2 do
        using var q: IEnumerable<int> := new Base<int>(2);
        using var w := new Sub<int>(1);
        var v := (if k = 0 then q else w);
        for var x in v do acc := acc + x; end;
      end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
    assertNoLeak(r);
}
