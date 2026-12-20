// Regression test for issue #10055's CROSS-MODULE shape — the half the
// same-module fix (37475cac1, `ienum_param_generic_source_multi_enumerator_
// class_10055_test.cpp`) does not reach.
//
// THE SUBJECT. An IMPORTED GENERIC source class `Three<T>: IEnumerable<T>`
// whose `GetEnumerator` names SEVERAL enumerator classes (`EnA<T>`, `EnB<T>`,
// `EnC<T>` — each with a DIFFERENT field layout, so the classes are not
// interchangeable). The importing module drives it through an
// `IEnumerable<int>` PARAMETER and an `IEnumerable<int>` LOCAL, and through
// the direct `for var x in n` site.
//
// WHAT THE DOCUMENTS REQUIRE. Spec §29.2 (v0.363): a `for` over an
// `IEnumerable<T>` value calls `GetEnumerator()` and drives THE ENUMERATOR IT
// RETURNS — that object's own `MoveNext` and `Current`, not another class's.
// Spec §14.2: an instance's identity is its type descriptor, so two classes
// are told apart at RUN TIME. Spec §14.1: a generic class's members run at
// the instantiation, so `Three<int>`'s enumerators are `EnA<int>` / `EnB<int>`
// / `EnC<int>`. Spec §2.8.3 rule 4: the cross-module surface of a type is
// the same on both sides of the boundary.
//
// THE DEFECT. The importer cannot read the imported source's `GetEnumerator`
// BODY: the §14.1/#783 loader does not re-parse a body that names a sibling
// type, and the sibling types are exactly what a multi-enumerator source's
// body names. So the class of the enumerator it returns is a RUN-TIME fact
// (§14.2) — and the importer had no way to learn it. `possibleEnumeratorClasses`
// gave NO set for a generic source (an instance carries a per-instantiation
// descriptor, #9907), so both faces of the protocol fell back to a GUESS:
// the direct site kept the FIRST candidate it found, the §29.2 wrapper kept
// the LAST, and the two faces disagreed.
//
// MEASURED on the base (r30-c1 @ 9b79db2f8), the issue's literal repro
// prints `140` where `700` is expected, and then dies with SIGSEGV (exit 139):
// the `EnB`/`EnC` enumerators were read through `EnA`'s members, past the
// end of a 24-byte instance. Under ASan the same program reports
// `heap-buffer-overflow ... READ of size 4 ... 12 bytes after 24-byte region`
// in `bz$exprget$Current` ← `bz$userenumenum$Three$EnC$Current`.
//
// THE FIX. The exporter PUBLISHES the per-CLASS identity of a public generic
// class (`bz$enumid$<qualified name>`, holding the ERASED descriptor its
// erased instances carry — §14.2 makes a generic class's identity
// PER-INSTANTIATION, and the exporter keeps those descriptors module-local),
// and the importer's §29.2 class switch tests the object's own descriptor
// (vtable slot 0) against it. The candidate set of an imported generic source
// is then the EXPORTER's classes, each told apart at run time — the same
// protocol the same-module shape uses (#9995 / #9908 / #10055's own fix).
//
// The row is RED on the base (the program prints a wrong sum and then
// SIGSEGVs) and GREEN with the fix.
//
// ORACLE. `runAotModules` — the multi-module member of the `runAot` family
// (tests/support/aot_support.hpp, #6379): the same forced-ASan sweep, the
// same leak oracle and the same {ran, exitCode, stdoutText, diagnostics}
// contract as a one-module `runAot` row. `ran` is asserted FIRST and
// unconditionally: a two-module build that fails to compile is `ran == false`,
// and asserting `ran` is what keeps that from reading as a pass.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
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
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// THE DEPENDENCY. `Three<T>` is the generic source; `EnA<T>` / `EnB<T>` /
// `EnC<T>` are its three enumerator classes, and they are NOT
// interchangeable: each keeps its counter at a DIFFERENT offset and pads the
// instance differently, so driving one through another's members reads the
// wrong field (and, at the base, past the end of the instance).
//
//   EnA<T>: _i: int @12, _v: T @16          -> 2 elements
//   EnB<T>: _pad: long @12, _v: T @20, _j: int @28 -> 3 elements
//   EnC<T>: _p1: long @12, _p2: long @20, _n: int @28, _v: T @32 -> 5 elements
const char* kLibSrc = R"BZL(
module Lib;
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
public class EnC<T>: IEnumerator<T>
  private _p1: long := 0L;
  private _p2: long := 0L;
  private _n: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _n := _n + 1;
    return _n <= 5;
  end MoveNext;
  public property Current: T => _v;
end EnC;
public class Three<T>: IEnumerable<T>
  public V: T := default(T);
  public K: int := 0;
  public method GetEnumerator(): owned IEnumerator<T>
    if K = 0 then return new EnA<T>(V); end if;
    if K = 1 then return new EnB<T>(V); end if;
    return new EnC<T>(V);
  end GetEnumerator;
end Three;
)BZL";

// THE IMPORTER. Three faces of the one protocol, all in the same program:
//   * the DIRECT site -- `for var x in n` over the imported generic source;
//   * the §29.2 WRAPPER -- the same source passed as an `IEnumerable<int>`
//     PARAMETER (`Sum(n)`);
//   * the §29.2 WRAPPER again -- the same source bound to an
//     `IEnumerable<int>` LOCAL and drained through it.
//
// The base drove the first two faces as DIFFERENT guessed classes (the direct
// site kept the FIRST candidate, the wrapper kept the LAST), which is the
// disagreement the issue names.
//
// THE ARITHMETIC. `V := 7`, so `EnA` yields 2 elements (14), `EnB` 3 (21)
// and `EnC` 5 (35): 70 per `k`. Each inner iteration contributes the direct
// sum (70 over the three `k`s) plus the parameter sum (70) plus the local
// sum (70) = 210; 200 outer iterations = 42000.
const char* kAppSrc = R"BZL(
module App;
import Lib;
public class Program
  private static method Sum(s: IEnumerable<int>): int
    var t := 0;
    for var x in s do t := t + x; end for;
    return t;
  end Sum;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      for var k in 0..<3 do
        using var n := new Three<int>();
        n.V := 7; n.K := k;
        for var x in n do acc := acc + x; end for;
        acc := acc + Sum(n);
        var viaLocal: IEnumerable<int> := n;
        acc := acc + Sum(viaLocal);
      end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

BEZEL_TEST(codegen_imported_generic_source_multi_enumerator_class_10055,
           imported_generic_source_enumerator_classes_told_apart_spec_29_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLibSrc});
    mods.push_back({"App", kAppSrc});
    JitResult r = bezel::test::runAotModules(mods, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "42000\n");
    assertNoLeak(r);
}
