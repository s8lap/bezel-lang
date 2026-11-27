// fix #9683 (§28.3.4 *Producers*, the "Any **call**" row; §28.3.5 *The
// announcement table* row 4; §28.8; K3.3; v0.360): a CALL whose callee's
// declared return type is a plain concrete class or interface type produces a
// BORROW ("Instance callee: Borrow, source = the receiver"), so passing its
// result to an `owned` PARAMETER is the §28.8 owned-sink error: "When a
// parameter is `owned`, the caller relinquishes ownership" — and the caller
// owns nothing here; the receiver does.
//
// THE DEFECT. The owned-argument sinks classify a non-identifier argument
// with `checkOwnedArgOtherBorrow` -> `ownedArgSourceIsBorrow`, whose tail
// does not classify a call (`new` / call shapes are left unflagged). So
// `Take(m.Get())` compiled clean, and both the callee and the receiver
// disposed the widget. MEASURED on the base (r43-c161-9550 @ 5d02421f5, the
// #9550 fix that introduced the call face for the owned-LOCATION stores):
// every rejection row below compiled clean and, under ASan, reported a
// heap-use-after-free on the first iteration (the loops run 200 times so the
// admitted pre-fix program cannot pass by luck).
//
// THE FIX consults the same call face (`callResultIsAnnouncedBorrow`) at the
// owned-argument sinks — a call, constructor and builtin owning-collection
// `owned` parameter, at a bare-statement call, a local initializer and a
// nested argument — and reports the existing §28.8 diagnostic.
//
// FAIL-WITHOUT / PASS-WITH. Every rejection row is RED on the base (the
// program compiled, so both "failed at compile time" and the needle fail).
// The one control is GREEN on both arms; it is red under the plausible wrong
// fix that classifies every class-typed call as a borrow without reading the
// `owned` marker (row 1) or that treats `new` / `move x` as borrows.
//
// NOT HERE: an EXPRESSION-BODIED method (`=> Take(m.Get())`) does not run the
// owned-argument dataflow at all, for every borrow form (a field read as
// well) — tracked as #8812 / #7904.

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
                  << " byte(s)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

const char* kNeedle =
    "a borrow cannot be passed where an `owned` value is required";

// The issue's types. `Maker` OWNS its widget, and `Get` / `GetN` / `GetI` are
// §28.3.5 row 4's instance cell (a borrow whose source is the receiver) in
// its plain, nullable and interface spellings; `Make` is row 1 (`owned`).
// `Holder`'s constructor and `Sink.Put` are `owned` sinks.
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
  private owned w: Widget;
  public constructor(owned w: Widget)
    this.w := w;
  end constructor;
  public method Get(): Widget => w;
  public method GetN(): Widget? => w;
  public method GetI(): IThing => w;
  public method Make(): owned Widget => new Widget();
end Maker;
public class Holder
  private owned w: Widget;
  public constructor(owned w: Widget)
    this.w := w;
  end constructor;
  public method N(): int => w.N;
end Holder;
public class Sink
  public method Put(owned w: Widget)
    w.Dispose();
  end Put;
end Sink;
)BZL";

void expectRejected(const std::string& program) {
    auto r = runAot(kPrelude + program);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNeedle));
}

}  // namespace

// The issue's repro, verbatim but for the loop count: `Take(m.Get())` as a
// bare statement. REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           issue_repro_bare_statement_call_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method Take(owned w: Widget)
    w.Dispose();
  end Take;
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      Take(m.Get());
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// The same argument inside a local's initializer (`var n := TakeN(m.Get());`).
// REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           local_initializer_call_argument_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method TakeN(owned w: Widget): int
    var n := w.N;
    w.Dispose();
    return n;
  end TakeN;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      var n := TakeN(m.Get());
      t := t + n;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
}

// The owned-parameter call nested as another call's argument
// (`Console.WriteLine(Take(m.Get()))`). REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           nested_call_argument_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method Take(owned w: Widget): int
    var n := w.N;
    w.Dispose();
    return n;
  end Take;
  static method Via(m: Maker): int
    var t := 0;
    Console.WriteLine(Take(m.Get()));
    return t;
  end Via;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      t := t + Via(m);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
}

// A CONSTRUCTOR's `owned` parameter: `new Holder(m.Get())`. REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           constructor_owned_parameter_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      using var h := new Holder(m.Get());
      t := t + h.N();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
}

// An instance method's `owned` parameter: `s.Put(m.Get())`. REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           instance_method_owned_parameter_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  public static method Main(): int
    using var s := new Sink();
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      s.Put(m.Get());
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// A builtin owning collection's `Add(owned item: T)`: the
// array would dispose a widget the receiver still owns. REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           owning_collection_add_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      using var ol := new OwningArray<Widget>();
      ol.Add(m.Get());
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// The nullable spelling, force-unwrapped: `Take(m.GetN()!)` (§17.8: the `!`
// asserts non-null and does not change what is borrowed). REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           force_unwrapped_nullable_call_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method Take(owned w: Widget)
    w.Dispose();
  end Take;
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      Take(m.GetN()!);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// A conditional both of whose arms are row-4 calls: borrowed meets
// borrowed to borrowed (§28.3.1 K7). REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           conditional_of_two_borrowing_calls_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method Take(owned w: Widget)
    w.Dispose();
  end Take;
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      using var m2 := new Maker(new Widget());
      var c := i < 100;
      Take((if c then m.Get() else m2.Get()));
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// An INTERFACE-typed declared return (`GetI(): IThing`) is row 4 too.
// REJECTED.
BEZEL_TEST(owned_param_call_borrow_9683,
           interface_typed_call_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method TakeI(owned w: IThing)
    w.Dispose();
  end TakeI;
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var m := new Maker(new Widget());
      TakeI(m.GetI());
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL");
}

// THE CONTROL — row 1, `new` and a marked `move`: `Take(m.Make())`,
// `Take(new Widget())`, `new Holder(m.Make())` and `Take(move x)` hand the
// sink an OWNED value and stay admitted, before and after the fix. 200
// iterations under the checked AOT oracle (ASan over the generated module,
// LSan at exit), so the legal path cannot regress into a leak or a double
// free.
BEZEL_TEST(owned_param_call_borrow_9683,
           owned_sources_admitted_28_3_5_row_1) {
    auto r = runAotChecked(kPrelude + R"BZL(
public class Program
  static method Take(owned w: Widget): int
    var n := w.N;
    w.Dispose();
    return n;
  end Take;
  public static method Main(): int
    var t := 0;
    using var m := new Maker(new Widget());
    for var i in 0 ..< 200 do
      t := t + Take(m.Make());
      t := t + Take(new Widget());
      using var h := new Holder(m.Make());
      t := t + h.N();
      var x := new Widget();
      t := t + Take(move x);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5600\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
