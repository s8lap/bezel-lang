// fix #9550 (§28.3.4 / §28.3.5 row 4 / §28.6, v0.360): a CALL whose callee's
// declared return type is a plain concrete class or interface type produces a
// BORROW, so storing its result into an `owned` field (or an owning
// inline-array slot) is the §28.6 borrow-store error.
//
// §28.3.4 *Producers*: "Any **call** — instance, static, or extension method,
// or a function-value invocation | Classified by the announcement table
// below: the callee's declared, pre-substitution return kind × callee kind
// decides. … A plain concrete class or interface type → **Borrowed** (row 4:
// instance — source the receiver; extension — the receiver parameter …;
// function value — see the row's note)". §28.3.5 row 4's note: "Instance
// callee: Borrow, source = the receiver", "Extension callee: Borrow, source =
// the receiver parameter", "Function-value invocation: Borrow … The result is
// never owned", and the row includes "a trivial-dispose class such as
// `Array<T>`".
//
// §28.6: "A **borrow** stored into an owned location — an `owned` field, an
// owning-collection slot, or an owned-state binding … — is an **error** …:
// the location's holder would dispose a value it does not own."
//
// THE DEFECT. The owned-location stores classify their source with
// `ownedArgSourceIsBorrow`, whose tail did not classify a CALL at all
// (`if (!id) return false;  // new / call / ...: not flagged`). So
// `r := m.Get();` and `private owned r: Widget := S.m.Get();` compiled clean,
// while the local-alias spelling of the SAME store (`var x := m.Get(); r :=
// x;`) was already refused — the dataflow's `producerState` classifies the
// call Borrowed. MEASURED on the base (r30-c1 @ eae8ee8f5): every rejection
// row below compiled clean, and the owned-receiver shape
// (`owned_receiver_call_store_rejected_28_6`) ran into an ASan
// heap-use-after-free in `Maker$DisposeCore` — the holder disposed the
// receiver's owned field, then the receiver disposed it again.
//
// THE FIX routes the owned-location stores (an `owned` field's declaration
// initializer and assignment, an owning inline-array slot, the lambda-body
// pre-pass) through `ownedLocationSourceIsBorrow`, which adds the call face
// (`callResultIsAnnouncedBorrow`): a user-method or function-value call whose
// `producerState` is Borrowed and whose result is a class or interface type.
//
// FAIL-WITHOUT / PASS-WITH. Every rejection row is RED on the base (the
// program compiled, so "failed at compile time" and the diagnostic needle
// both fail). The one control is GREEN on both arms; it is red under the
// plausible wrong fix that classifies every class-typed user call as a borrow
// without reading the declared `owned` marker (row 1).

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

// LeakSanitizer counted nothing: it prints a SUMMARY line only on a leak.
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
const char* kSlotNeedle = "a borrow cannot be stored into an owning array slot";
const char* kRemedyNeedle =
    "store an owned value with `new`, `move`, an owned-returning call, or a "
    "consumed `owned` parameter";

// The issue's types: `Maker.Get()` is §28.3.5 row 4's instance cell (a borrow
// whose source is the receiver); `GetN` / `GetI` are the nullable and
// interface spellings of the same row; `Make` is row 1 (`owned`).
const std::string kPrelude = R"BZL(
module P;
public interface IThing
  method Val(): int;
end IThing;
public class Widget: IThing
  public N: int;
  public constructor()
    N := 7;
  end constructor;
  public method Val(): int => N;
end Widget;
public class Maker
  private w: Widget;
  public constructor(w: Widget)
    this.w := w;
  end constructor;
  public method Get(): Widget => w;
  public method GetN(): Widget? => w;
  public method GetI(): IThing => w;
  public method Make(): owned Widget => new Widget();
end Maker;
public class S
  public static readonly m: Maker := new Maker(new Widget());
end S;
)BZL";

const std::string kMainUsingHolder = R"BZL(
public class Program
  public static method Main(): int
    using var h := new Holder();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL";

const std::string kMainNoHolder = R"BZL(
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL";

void expectRejected(const std::string& src, const char* needle) {
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRemedyNeedle));
}

}  // namespace

// The issue's DECLARATION spelling, verbatim: an `owned` field's declaration
// initializer holds `S.m.Get()`, a row-4 instance call. REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           issue_repro_declaration_initializer_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget := S.m.Get();
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// The issue's CONSTRUCTOR-BODY spelling, verbatim. REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           issue_repro_constructor_body_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget;
  public constructor()
    r := S.m.Get();
  end constructor;
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// The receiver OWNS the value the call lends: `Maker.w` is an `owned` field,
// so the holder and the receiver would BOTH dispose it. MEASURED on the base:
// compiled clean and, under ASan, heap-use-after-free in `Maker$DisposeCore`
// on the first iteration. 200 iterations so the admitted (pre-fix) program
// cannot pass by luck. REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           owned_receiver_call_store_rejected_28_6) {
    expectRejected(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Maker
  private owned w: Widget;
  public constructor(owned w: Widget)
    this.w := w;
  end constructor;
  public method Get(): Widget => w;
end Maker;
public class Holder
  private owned r: Widget? := null;
  public method Set(m: Maker)
    r := m.Get();
  end Set;
end Holder;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      using var h := new Holder();
      h.Set(m);
      total := total + m.Get().N;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// Row 4 is "plain concrete class OR INTERFACE type": an interface-typed
// return is the same borrow. REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550, interface_return_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: IThing;
  public constructor()
    r := S.m.GetI();
  end constructor;
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// Row 4's EXTENSION cell: "Borrow, source = the receiver parameter".
// REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550, extension_callee_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public extension Maker
  public method Peek(): Widget => this.Get();
end extension;
public class Holder
  private owned r: Widget;
  public constructor()
    r := S.m.Peek();
  end constructor;
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// Row 4's FUNCTION-VALUE cell: "Borrow … The result is never owned".
// REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           function_value_invocation_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget;
  public constructor(f: () -> Widget)
    r := f();
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// Keying reads the declared return "with nullability stripped": `Widget?` is
// row 4, and `!` (§17.8) does not turn the borrow into an owned value.
// REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550, nullable_return_bang_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget;
  public constructor()
    r := S.m.GetN()!;
  end constructor;
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// A conditional whose value arm is the call and whose other arm is `null`:
// the `null` arm owns nothing (K7.5 absorbs it), so the meet is the call's
// borrow. REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           conditional_call_or_null_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget?;
  public constructor(c: bool)
    r := (if c then S.m.Get() else null);
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder(true);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// Row 4 includes "a trivial-dispose class such as `Array<T>`". REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550,
           trivial_dispose_array_return_rejected_28_6) {
    expectRejected(R"BZL(
module P;
public class AM
  private owned a: Array<int> := new Array<int>();
  public method Get(): Array<int> => a;
end AM;
public class Holder
  private owned r: Array<int>;
  public constructor(am: AM)
    r := am.Get();
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// §28.6's "owning-collection slot": an owning inline-array slot is the same
// owned location, through the same handler. REJECTED with the slot wording.
BEZEL_TEST(owned_field_call_borrow_9550,
           owning_inline_array_slot_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  public constructor()
    var a: [2 owned]Widget? := [new Widget(), new Widget()];
    a[0] := S.m.Get();
  end constructor;
end Holder;
)BZL" + kMainUsingHolder,
                   kSlotNeedle);
}

// The same store written in a LAMBDA body (the lambda-body pre-pass applies
// the same owned-location classifier). REJECTED.
BEZEL_TEST(owned_field_call_borrow_9550, lambda_body_store_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Go()
    var f := lambda(): int => do
      r := S.m.Get();
      return 0;
    end;
    var z := f();
  end Go;
end Holder;
)BZL" + kMainUsingHolder,
                   kFieldNeedle);
}

// THE CONTROL — row 1: a call whose declared return is `owned Widget` is an
// OWNED production, admitted before and after the fix. 200 iterations under
// the checked AOT oracle (ASan over the generated module, LSan at exit), so
// the legal path cannot regress into a leak or a double free. Red under a
// wrong fix that classifies every class-typed user call as a borrow without
// reading the `owned` marker (`producerState`'s row-1 arm).
BEZEL_TEST(owned_field_call_borrow_9550,
           owned_returning_call_admitted_28_3_5_row_1) {
    auto r = runAotChecked(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Maker
  public method Make(): owned Widget => new Widget();
end Maker;
public class Holder
  private owned r: Widget;
  public constructor(m: Maker)
    r := m.Make();
  end constructor;
  public method N(): int => r.N;
end Holder;
public class Program
  public static method Main(): int
    var total := 0;
    using var m := new Maker();
    for var i in 0 ..< 200 do
      using var h := new Holder(m);
      total := total + h.N();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
