// fix #9565 — a user INTERFACE that extends the builtin `IEnumerable<T>` was
// refused as the RECEIVER of the stdlib §5 sequence operators
// (`s.Count()` with `s: IMine`).
//
// WHAT THE DOCUMENTS REQUIRE. spec §26.5 step 2 (v0.360): "the compiler
// searches ... for extension blocks on `x`'s type, base types, or implemented
// interfaces". stdlib §4.12 declares `public interface IEnumerable<out T>` and
// stdlib §5 declares the `public extension IEnumerable<T>` block, so a value
// whose static type is `interface IMine: IEnumerable<int>` reaches the §5
// operators — directly, through a second user interface (`IA: IB`,
// `IB: IEnumerable<int>`) and through a generic `IG<T>: IEnumerable<T>` at its
// instantiation. #9491 already admitted a user CLASS `Src: IMine`; the
// interface-typed receiver was still refused (the base's own diagnostic:
// "the stdlib §5 operator `Count` cannot be applied to a value whose static
// type is the user interface `IMine`").
//
// THE MECHANISM. The builtin `IEnumerable<T>` carries no itable slot, so
// codegen devirtualizes the receiver to the one `GetEnumerator` every
// implementing class shares — the rule the `for`-in path already applies to
// the same interface (#1776) — and refuses LOUDLY (never miscompiles) when the
// implementers' `GetEnumerator` methods are distinct.
//
// THE ORACLE is the RUN under ASan/LSan, 200 iterations, stdout pinned.
// The controls (a name the interface DECLARES still wins over §5 — §26.5 step
// 1; an interface that does NOT extend `IEnumerable<T>` is still refused with
// the "no member on interface" wording) are green on the base and live in the
// lane's corpus-candidates directory, not here.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// An enumerator that yields 1, 2, 3, 4, and the class that implements the
// user interfaces by handing it out.
const char* kDecls = R"BZL(
module P9565;
import System;
import System.Collections;
public interface IMine: IEnumerable<int>
end IMine;
public interface IB: IEnumerable<int>
end IB;
public interface IA: IB
end IA;
public interface IG<T>: IEnumerable<T>
end IG;
public class En: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _i >= 4 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: int => _i;
end En;
public class Src: IMine, IA, IG<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En();
  end GetEnumerator;
end Src;
)BZL";

}  // namespace

// The issue's repro, widened to the operators the brief names (Count, Sum,
// Where(..).ToArray(), First, Any, Select, OrderBy) and `for`-in, 200x.
// RED on the base: refused ("cannot be applied to a value whose static type
// is the user interface `IMine`"), so `ran == false`.
// GREEN with the fix: 4 / 10 / 1 / True / 2 / 100 / 4 / 10, then the 200x
// checksum 200 * (4 + 10 + 1 + 1 + 2 + 100 + 4 + 10) = 26400.
BEZEL_TEST(user_enumerable_interface_receiver_9565,
           interface_extending_ienumerable_is_a_section_5_receiver) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Report(s: IMine)
    Console.WriteLine(s.Count());
    Console.WriteLine(s.Sum());
    Console.WriteLine(s.First());
    Console.WriteLine(s.Any());
    Console.WriteLine(s.Where(lambda(x) => x mod 2 = 0).ToArray().Count);
    Console.WriteLine(s.Select(lambda(x) => x * 10).Sum());
    Console.WriteLine(s.OrderByDescending(lambda(x) => x).First());
    var t := 0;
    for var x in s do
      t := t + x;
    end;
    Console.WriteLine(t);
  end Report;
  public static method Main(): int
    using var r: IMine := new Src();
    Report(r);
    var acc := 0;
    for var i in 0..<200 do
      using var s: IMine := new Src();
      acc := acc + s.Count();
      acc := acc + s.Sum();
      acc := acc + s.First();
      if s.Any() then acc := acc + 1; end;
      acc := acc + s.Where(lambda(x) => x mod 2 = 0).ToArray().Count;
      acc := acc + s.Select(lambda(x) => x * 10).Sum();
      acc := acc + s.OrderByDescending(lambda(x) => x).First();
      for var x in s do
        acc := acc + x;
      end;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "4\n10\n1\nTrue\n2\n100\n4\n10\n26400\n");
}

// The two-level chain `IA: IB`, `IB: IEnumerable<int>` and the generic
// `IG<T>: IEnumerable<T>` read at `IG<int>`: T is bound through the extension
// chain (spec §26.5 step 2, §14.1). RED on the base (refused).
// GREEN with the fix: IA.Count() = 4, IG<int> Select(+1).Sum() = 14; 200x.
BEZEL_TEST(user_enumerable_interface_receiver_9565,
           two_level_and_generic_interface_chains_bind_the_element_type) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a: IA := new Src();
      using var g: IG<int> := new Src();
      acc := acc + a.Count();
      acc := acc + g.Select(lambda(x) => x + 1).Sum();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "3600\n");
}

// A fresh `owned IMine` temporary as the receiver: the materialization owns
// and disposes it (§28.3 K8), 200x, no leak and no use-after-free.
// RED on the base (refused).
BEZEL_TEST(user_enumerable_interface_receiver_9565,
           owned_interface_temporary_receiver_is_disposed_once) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Make(): owned IMine
    return new Src();
  end Make;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      acc := acc + Make().Count();
      acc := acc + Make().Where(lambda(x) => x > 2).Sum();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "2200\n");
}

// Implementing classes whose `GetEnumerator` methods are DISTINCT: no single
// call is sound without runtime dispatch (the builtin `IEnumerable<T>` has no
// itable slot), so the shape is refused LOUDLY with a real diagnostic — the
// `for`-in path's #1779 rule — never miscompiled. RED on the base only by its
// wording (the base refuses ALL interface receivers with a different text).
BEZEL_TEST(user_enumerable_interface_receiver_9565,
           polymorphic_implementers_are_refused_with_a_diagnostic) {
    auto r = runAot(std::string(kDecls) + R"BZL(
public class Src2: IMine
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En();
  end GetEnumerator;
end Src2;
public class Program
  public static method Main(): int
    using var s: IMine := new Src();
    Console.WriteLine(s.Count());
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is polymorphic: its implementing classes define distinct "
           "`GetEnumerator` methods"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "internal:"));
}
