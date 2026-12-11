// Regression test for issue #10055 -- a user GENERIC source whose
// `GetEnumerator` names TWO enumerator classes was driven as the FIRST class
// when the source was passed as an `IEnumerable<T>` PARAMETER (or bound to an
// `IEnumerable<T>` local), so the other class's enumerator was read through
// the wrong class's members.
//
// WHAT THE DOCUMENTS REQUIRE. Spec §29.2 (v0.361): a `for` over an
// `IEnumerable<T>` value calls `GetEnumerator()` and drives THE ENUMERATOR IT
// RETURNS -- `MoveNext` and `Current` of that object, not of another class.
// Spec §14.1: a generic class's members run at the instantiation, so
// `Two<int>`'s enumerators are `EnA<int>` / `EnB<int>`. Spec §14.2: an
// instance's identity is its per-instantiation type descriptor, so the two
// enumerator classes are told apart at run time. Spec §5.1: the §29.2
// wrapper a user class takes when it is viewed as `IEnumerable<T>` is the
// SAME protocol as the direct `for x in src` site -- one protocol, one
// answer.
//
// THE DEFECT. Issue #9995 gave the DIRECT site (`for x in src`) the generic
// source's enumerator SET (`genericSourceEnumeratorArms` ->
// `emitEnumeratorClassSwitch`, each arm at the source's own instantiation).
// The §29.2 WRAPPER -- the shape a user class takes when it is passed as an
// `IEnumerable<T>` ARGUMENT, bound to an `IEnumerable<T>` LOCAL, or drained
// by a §5 terminal -- did NOT get it: `possibleEnumeratorClasses` gives no
// set for a generic source (an instance carries a per-instantiation
// descriptor, #9907), so the wrapper fell through to #9841's
// `returnedEnumeratorClass` -- "the FIRST class the return expressions name"
// -- a GUESS -- and baked that one class's `MoveNext` / `Current` into its
// vtable.
//
// MEASURED on the base (r30-c1), the issue's literal repro prints `8 / 0 / 8`
// where `8 / 12 / 8` is expected: the `EnB` enumerator (three elements) was
// read through `EnA`'s members and contributed nothing.
//
// THE FIX. `wrapUserClassAsIEnumerable` reads the generic source's enumerator
// SET the same way the direct site does, so the wrapper's `MoveNext` /
// `Current` test the enumerator's per-instantiation descriptor (§14.2) at
// run time and drive the arm the object IS.
//
// The row is RED on the base (the program prints `3200` where `8000` is
// expected) and GREEN with the fix.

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

// ISSUE #10055's LITERAL REPRO (`p4_iface_param.bzl`), looped 200x so the
// answer is unambiguous: the source `Two<int>` returns `EnA<int>` (two
// elements) for `k = 0` and `EnB<int>` (three elements) for `k = 1`, and the
// value reaches the loop through an `IEnumerable<int>` PARAMETER and through
// an `IEnumerable<int>` LOCAL.
//
// Per iteration: 8 (parameter, `EnA`) + 12 (parameter, `EnB`) + 8 (local,
// `EnA`) + 12 (local, `EnB`) = 40; 200 x 40 = 8000.
// Base: 8 + 0 + 8 + 0 = 16; 200 x 16 = 3200 -- the `EnB` enumerator read
// through `EnA`'s members contributes nothing.
BEZEL_TEST(codegen_ienum_param_generic_source_multi_enumerator_class_10055,
           two_int_enumerator_classes_through_ienum_parameter_and_local_200x) {
    auto r = runAot(R"BZL(
module P;
public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnA;
public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
end EnB;
public class Two<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int) _v := v; _k := k; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end Two;
public class Program
  private static method Sum(s: IEnumerable<int>): int
    var t := 0;
    for var x in s do t := t + x; end;
    return t;
  end Sum;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a := new Two<int>(4, 0);
      using var b := new Two<int>(4, 1);
      acc := acc + Sum(a);
      acc := acc + Sum(b);
      var viaParamA: IEnumerable<int> := a;
      var viaParamB: IEnumerable<int> := b;
      var t := 0;
      for var x in viaParamA do t := t + x; end;
      acc := acc + t;
      t := 0;
      for var x in viaParamB do t := t + x; end;
      acc := acc + t;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "8000\n");
    assertNoLeak(r);
}
