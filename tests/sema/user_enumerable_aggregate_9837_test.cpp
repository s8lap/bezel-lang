// fix #9837 (stdlib §5 Aggregate, §4.12 IEnumerable<T>, v0.360): `Aggregate(seed,
// fold)` over a USER class implementing `IEnumerable<T>` with an UNANNOTATED fold
// lambda left the element parameter unseeded (a user class carries no generic
// argument of its own), so a `string` element mis-typed: `a + x.Length` folded
// to 0 and a string accumulator crashed in `bz_string_to_utf8z`. Every program
// loops 200 times so a heap defect cannot hide.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's own declarations: a one-shot enumerator that yields exactly
// one element (5), and the class that implements `IEnumerable<int>` by
// handing it out. `Source` is a SEQUENCE OF `int` by its declaration
// (stdlib §4.12 / spec §14.2) — the compiler's own `for`-in path already
// enumerated it.
std::string kDecls = R"BZL(
public class NEn: IEnumerator<string>
  private _i: int := 0;
  private _v: string;
  public constructor(v: string) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
end NEn;
public class NGen: IEnumerable<string>
  private _v: string;
  public constructor(v: string) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new NEn(_v);
  end GetEnumerator;
end NGen;
)BZL";

std::string run(const std::string& body, const std::string& extra = "") {
    return "module P9837;\nimport System;\nimport System.Collections;\n" +
           kDecls + extra + "public class Program\n  public static method Main(): int\n" +
           body + "    return 0;\n  end Main;\nend Program;\n";
}

}  // namespace

// Red on r30-c1: prints 0 per iteration (acc 0), green: 6 per iteration.
BEZEL_TEST(user_enumerable_aggregate_9837, int_accumulator_string_element) {
    expectClean(runAotChecked(run(R"BZL(    var t := 0;
    for var i in 0..<200 do
      using var s := new NGen("ab");
      t := t + s.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
)BZL")), 0, "1200\n");
}

// Red on r30-c1: SEGV in bz_string_to_utf8z.
BEZEL_TEST(user_enumerable_aggregate_9837, string_accumulator_string_element) {
    expectClean(runAotChecked(run(R"BZL(    var n := 0;
    for var i in 0..<200 do
      using var s := new NGen("ab");
      var r := s.Aggregate("", lambda(a, x) => a + x);
      n := n + r.Length;
    end for;
    Console.WriteLine(n);
)BZL")), 0, "1200\n");
}

// The interface-typed receiver of the same class.
BEZEL_TEST(user_enumerable_aggregate_9837, interface_typed_receiver) {
    expectClean(runAotChecked(run(R"BZL(    var t := 0;
    for var i in 0..<200 do
      using var s := new NGen("ab");
      var e: IEnumerable<string> := s;
      t := t + e.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
)BZL")), 0, "1200\n");
}

// A generic user source Gen<string> (#9810 shape).
BEZEL_TEST(user_enumerable_aggregate_9837, generic_user_source) {
    expectClean(runAotChecked(run(R"BZL(    var t := 0;
    for var i in 0..<200 do
      using var s := new GGen<string>("ab");
      t := t + s.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
)BZL", R"BZL(
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class GGen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end GGen;
)BZL")), 0, "1200\n");
}
