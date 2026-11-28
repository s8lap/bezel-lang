// fix #9762 (§28.3 *State match on reassignment*, §28.3.4 *Producers* "Any
// call", §28.3.5 row 4, §28.6, §28.11, stdlib §2.16, v0.360): the three
// spellings of a call-returned borrow stored into an OWNING location that
// #9550 / #9695 left admitted.
//
// §28.6 (v0.360): "A **borrow** stored into an owned location — an `owned`
// field, an owning-collection slot, or an owned-state binding (§28.3's *State
// match on reassignment*) — is an **error** ...: the location's holder would
// dispose a value it does not own." §28.3.5 row 4: a call whose declared
// return is a plain class type is a **Borrow**, source the receiver
// (`Shared<T>.Get(): T`, stdlib §2.16, or a user `method Get(): Widget`).
//
// THE DEFECT. MEASURED on the base (r30-c1 @ c90452303), each repro compiled
// clean and, under ASan, the holder / local / array and the call's receiver
// both disposed the payload (heap-use-after-free):
//   1. a `case` EXPRESSION arm result stored into an `owned` field
//      (`r := (case k of 1 => sh.Get(), _ => null);`);
//   2. an owned-state local reassigned from a borrow (`x := sh.Get();`);
//   3. an `OwningArray` element store (`xs[0] := sh.Get();`).
// The same three shapes with a USER borrow-returning method behave alike.
//
// FAIL-WITHOUT / PASS-WITH. Every rejection row compiled clean on the base;
// the one control (owned producers and borrowed destinations admitted) is
// green on both arms.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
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

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

const char* kFieldNeedle = "a borrow cannot be stored into an `owned` field";
const char* kParamNeedle =
    "a borrow cannot be passed where an `owned` value is required";
const char* kLocalNeedle =
    "cannot assign a BORROW to `x`: `x` is in the OWNED state";

const std::string kPrelude = R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Src
  private owned w: Widget;
  public constructor()
    w := new Widget();
  end constructor;
  public method Get(): Widget => w;
end Src;
)BZL";

const std::string kMain = R"BZL(
public class Program
  public static method Main(): int
    var i := 0;
    while i < 200 do
      using var h := new Holder();
      h.Run();
      i += 1;
    end;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL";

// A holder whose `Run` body is `body`, with `sh: Shared<Widget>` (builtin
// borrow `sh.Get()`) and `src: Src` (user borrow `src.Get()`) in scope.
std::string holder(const std::string& fields, const std::string& body) {
    return kPrelude + "public class Holder\n" + fields +
           "  public constructor() end constructor;\n"
           "  public method Run()\n"
           "    using var sh := new Shared<Widget>(new Widget());\n"
           "    using var src := new Src();\n"
           "    var k := 1;\n" +
           body + "  end Run;\nend Holder;\n" + kMain;
}

void expectRejected(const std::string& src, const char* needle) {
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
}

const std::string kOwnedField = "  private owned r: Widget? := null;\n";

}  // namespace

// 1. The issue's `u3_case_arm` repro: a `case` arm result into an `owned`
// field. REJECTED (§28.6, §28.3 arm-meet row).
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           case_arm_shared_get_into_owned_field_rejected_28_6) {
    expectRejected(
        holder(kOwnedField,
               "    r := (case k of 1 => sh.Get(), _ => null);\n"),
        kFieldNeedle);
}

// 1b. The user-method twin (`g1_user_u3_case`). REJECTED.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           case_arm_user_borrow_into_owned_field_rejected_28_6) {
    expectRejected(
        holder(kOwnedField,
               "    r := (case k of 1 => src.Get(), _ => null);\n"),
        kFieldNeedle);
}

// 2. The issue's `u1_owned_local_reassign` repro: an owned-state local
// reassigned from `Shared<T>.Get()`. REJECTED (§28.3 state match, item 1).
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owned_local_reassigned_from_shared_get_rejected_28_3) {
    expectRejected(holder("",
                          "    var x := new Widget();\n"
                          "    x := sh.Get();\n"
                          "    Console.WriteLine(x.N);\n"),
                   kLocalNeedle);
}

// 2b. The user-method twin (`g2_user_u1_local`). REJECTED.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owned_local_reassigned_from_user_borrow_rejected_28_3) {
    expectRejected(holder("",
                          "    var x := new Widget();\n"
                          "    x := src.Get();\n"
                          "    Console.WriteLine(x.N);\n"),
                   kLocalNeedle);
}

// 2c. The `case` arm-meet of call borrows into an owned-state local.
// REJECTED (the arm-meet is a borrow, K7).
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owned_local_reassigned_from_case_of_borrows_rejected_28_3) {
    expectRejected(
        holder("",
               "    var x := new Widget();\n"
               "    x := (case k of 1 => sh.Get(), _ => src.Get());\n"
               "    Console.WriteLine(x.N);\n"),
        kLocalNeedle);
}

// 2d. The same reassignment inside a LAMBDA body (the lambda pre-pass arm).
// REJECTED.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owned_local_reassigned_from_shared_get_in_lambda_rejected_28_3) {
    expectRejected(
        holder("",
               "    var f := lambda(): int =>\n"
               "      do\n"
               "        var x := new Widget();\n"
               "        x := sh.Get();\n"
               "        return x.N;\n"
               "      end;\n"
               "    Console.WriteLine(f());\n"),
        kLocalNeedle);
}

// 3. The issue's `u9_slot_elem` repro: an `OwningArray` element store of
// `Shared<T>.Get()`. REJECTED (§28.6 owning-collection slot, §28.11).
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owning_array_element_store_shared_get_rejected_28_11) {
    expectRejected(holder("",
                          "    using var xs := new OwningArray<Widget>();\n"
                          "    xs.Add(new Widget());\n"
                          "    xs[0] := sh.Get();\n"),
                   kParamNeedle);
}

// 3b. The user-method twin (`g3_user_u9_slot`). REJECTED.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owning_array_element_store_user_borrow_rejected_28_11) {
    expectRejected(holder("",
                          "    using var xs := new OwningArray<Widget>();\n"
                          "    xs.Add(new Widget());\n"
                          "    xs[0] := src.Get();\n"),
                   kParamNeedle);
}

// 3c. A `case` arm-meet of call borrows into the element slot. REJECTED.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owning_array_element_store_case_of_borrows_rejected_28_11) {
    expectRejected(
        holder("",
               "    using var xs := new OwningArray<Widget>();\n"
               "    xs.Add(new Widget());\n"
               "    xs[0] := (case k of 1 => sh.Get(), _ => src.Get());\n"),
        kParamNeedle);
}

// THE CONTROL. The three positions admit what they must: an OWNED producer
// (`.Dup()`, a user method returning `owned`, `OwningStack.Pop()`, `new`) in
// each; a borrow into a polymorphic-null / borrowed-state local and into a
// BORROWING `Array<T>` element (§28.3 adoption; §28.11); value-typed locals
// and elements. 200 iterations under the checked AOT oracle. Red under a wrong
// fix that rejects every call whose NAME is on the borrow list (`Get`, `Pop`,
// `First`) or every call at the three positions without the owned-return
// gating.
BEZEL_TEST(owned_location_call_borrow_case_local_slot_9762,
           owned_producers_and_borrowed_destinations_admitted_28_3_28_11) {
    auto r = runAotChecked(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor() N := 7; end constructor;
  public constructor(n: int) N := n; end constructor;
  public method Dup(): owned Widget => new Widget(N);
end Widget;
public class Src
  private owned w: Widget;
  public constructor() w := new Widget(); end constructor;
  public method Get(): Widget => w;
  public method Make(): owned Widget => new Widget(3);
end Src;
public class Holder
  private owned r: Widget? := null;
  public constructor() end constructor;
  public method Run(): int
    using var sh := new Shared<Widget>(new Widget());
    using var src := new Src();
    var k := 1;
    r := (case k of 1 => sh.Get().Dup(), _ => null);
    r := (case k of 1 => src.Make(), _ => new Widget(2));
    var x := new Widget(1);
    x := sh.Get().Dup();
    x := src.Make();
    using var os := new OwningStack<Widget>();
    os.Push(new Widget(9));
    x := os.Pop();
    var q: Widget? := null;
    q := sh.Get();
    var b := sh.Get();
    b := src.Get();
    using var xs := new OwningArray<Widget>();
    xs.Add(new Widget());
    xs.Add(new Widget());
    xs[0] := sh.Get().Dup();
    xs[1] := src.Make();
    os.Push(new Widget(6));
    xs[1] := os.Pop();
    var ys := new Array<Widget>();
    ys.Add(sh.Get());
    ys[0] := src.Get();
    var vs := new Array<int>();
    vs.Add(1);
    var n := 2;
    n := vs.First();
    vs[0] := vs.First();
    var f := lambda(): int =>
      do
        var lx := new Widget(3);
        lx := sh.Get().Dup();
        lx := src.Make();
        return lx.N;
      end;
    return r!.N + x.N + q!.N + b.N + xs[0].N + xs[1].N + ys[0].N + n + vs[0] + f();
  end Run;
end Holder;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      total := total + h.Run();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "10200\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
