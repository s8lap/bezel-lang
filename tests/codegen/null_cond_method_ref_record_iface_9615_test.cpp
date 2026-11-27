// fix #9615 (also filed as #9647) — a `?.` METHOD REFERENCE over a RECORD or an
// INTERFACE receiver formed NO function value at all (§7.5, §27.6,
// v0.360).
//
// THE DEFECT. §7.5: `x?.M` is `null` for a null receiver and otherwise the
// SAME value `x.M` is; §27.6: a reference to an instance method forms a
// function value bound to the receiver (by reference for a class- or
// interface-typed receiver, by copy for a record). #9602 formed that value for
// a CLASS receiver only: a record or an interface receiver fell through the
// `?.` arm, the whole expression lowered to NOTHING (the #2434 zero-init
// degradation) and the local held a NULL function value. MEASURED on the base
// (r30-c1 @ 4bfc2ba76): calling it threw System.NullReferenceException, `?? G`
// over a non-null receiver SEGVed, and `q = null` was TRUE for a non-null
// interface receiver. The `.` / `!.` spelling of the same member worked.
//
// NOT COVERED HERE. A STATIC method named through `?.` (`hn?.S`, #9615's third
// shape): §22.12 rejects `h.S` ("a static member must be accessed through the
// type name, not an instance"), so the `?.` spelling is a missing REJECTION
// (sema), not a function value to form. Filed separately.
//
// ORACLE. Rows 2 and 4 are `runAotChecked` (ASan + LSan over the generated
// module). Rows 1 and 3 bind the reference to a NULLABLE function local and
// then to `q!` (the issue's literal shape), which leaks its cell in the `.`
// spelling too (#9642, filed separately and NOT claimed here), so they assert
// the program's output and exit code with `runAot`.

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

// Ran under the checked oracle, exited 0, printed exactly `out`, and neither
// AddressSanitizer, the §28.9 over-release check nor LeakSanitizer fired.
void expectCheckedClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's literal record repro (#9647): a `?.` reference over a
// RECORD receiver, two overloads selected by the target function type. The
// `.` spelling prints `100` then `6`.
//
// RED on the base: System.NullReferenceException at the first call.
// ===========================================================================
BEZEL_TEST(null_cond_method_ref_record_iface_9615,
           record_receiver_reference_calls_selected_overload_spec_7_5_27_6) {
    JitResult r = runAot(R"BZL(
module M;
public record Rx(V: int)
  public method M(i: int): int => i + V;
  public method M(s: string): int => 100;
end Rx;
public class Program
  public static method Main(): int
    var r: Rx? := new Rx(5);
    var q: ((string) -> int)? := r?.M;
    var g := q!;
    Console.WriteLine(g("a"));
    var q2: ((int) -> int)? := r?.M;
    var g2 := q2!;
    Console.WriteLine(g2(1));
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "100\n6\n");
}

// ===========================================================================
// ROW 2 — #9615's record repro `rn?.M ?? G` over a record whose payload is a
// runtime-managed `string` (§28.9). The non-null receiver selects the bound
// reference, the null receiver the right operand (§7.7). The receiver is
// reassigned to null AFTER the capture is formed, so the by-copy capture
// (§27.6) must own its own reference on the payload — the `.` form's
// #9442 machinery — or ASan reports a use-after-free / a leak. 200
// iterations: `M(1)` = 1 + 10 + 6 = 17 per non-null read, `G(1)` = 2.
// Total 200 x 19 = 3800.
//
// RED on the base: SEGV at offset 8 (the null function cell read).
// ===========================================================================
BEZEL_TEST(null_cond_method_ref_record_iface_9615,
           record_receiver_coalesce_and_string_payload_capture_spec_7_7_27_6) {
    expectCheckedClean(runAotChecked(R"BZL(
module M;
public record Rx(A: int, Name: string)
  public method M(i: int): int => i + A + Name.Length;
end Rx;
public class Program
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var s := "shared";
    var sum := 0;
    for var i in 0 ..< 200 do
      var rn: Rx? := new Rx(10, s);
      var r := rn?.M ?? G;
      rn := null;
      sum := sum + r(1);
      var rm: Rx? := null;
      var r2 := rm?.M ?? G;
      sum := sum + r2(1);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "3800\n");
}

// ===========================================================================
// ROW 3 — the interface receiver (#9647's `o_iface`, #9615's `q2b`): the
// reference over `IH?` dispatches through the interface, selects the overload
// the target names, and is NOT null for a non-null receiver (#9615: `q = null`
// was TRUE).
//
// RED on the base: `True`, then System.NullReferenceException.
// ===========================================================================
BEZEL_TEST(null_cond_method_ref_record_iface_9615,
           interface_receiver_reference_is_formed_spec_7_5_27_6) {
    JitResult r = runAot(R"BZL(
module M;
public interface IH
  method M(i: int): int;
  method M(s: string): int;
end IH;
public class Hx: IH
  public method M(i: int): int => i + 5;
  public method M(s: string): int => 100;
  public constructor() end constructor;
end Hx;
public class Program
  public static method Main(): int
    using var h := new Hx();
    var hn: IH? := h;
    var q: ((string) -> int)? := hn?.M;
    Console.WriteLine(q = null);
    var g := q!;
    Console.WriteLine(g("a"));
    var q2: ((int) -> int)? := hn?.M;
    Console.WriteLine(q2!(1));
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\n100\n6\n");
}

// ===========================================================================
// ROW 4 — the interface receiver's `??` join over 200 iterations under the
// checked oracle: each `hn?.M ?? G` forms a +1 cell the local gives back
// exactly once (§28.9), and an interface receiver is captured by REFERENCE
// (§27.6), so nothing double-frees the receiver. Even `i` binds the receiver
// (`M(i)` = i + 5: 9900 + 5 x 100 = 10400), odd `i` leaves it null so §7.7
// selects `G` (`i + 1`: 10000 + 100 = 10100). Total 20500.
//
// RED on the base: SEGV at offset 8 on the first iteration.
// ===========================================================================
BEZEL_TEST(null_cond_method_ref_record_iface_9615,
           interface_receiver_coalesce_loop_is_clean_spec_7_7_27_6_28_9) {
    expectCheckedClean(runAotChecked(R"BZL(
module M;
public interface IH
  method M(i: int): int;
end IH;
public class Hx: IH
  public method M(i: int): int => i + 5;
  public constructor() end constructor;
end Hx;
public class Program
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: IH? := null;
      if i mod 2 = 0 then hn := h; end if;
      var q := hn?.M ?? G;
      sum := sum + q(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL"),
                       "20500\n");
}
