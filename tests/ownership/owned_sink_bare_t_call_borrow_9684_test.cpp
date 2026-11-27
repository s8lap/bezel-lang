// fix #9684 (§28.3.5 *The announcement table* row 5; §28.3
// *Bare-type-parameter returns*; §28.6; §28.8; v0.360): a call whose callee's
// declared return is a BARE TYPE PARAMETER with a non-empty potential source
// set is a "**Borrow** at class/interface substitutions" (row 5). At
// `Box<Widget>`, `b.Get()` over `method Get(): T => v;` is a borrow of the
// receiver's value, so storing it into an `owned` field is §28.6's
// borrow-store error ("A **borrow** stored into an owned location — an `owned`
// field … — is an **error** …: the location's holder would dispose a value it
// does not own"), and passing it to an `owned` parameter is §28.8's.
//
// THE DEFECT. #9550's call face (`callResultIsAnnouncedBorrow`) classified
// row 4 only: it answered false for a bare-type-parameter declared return. So
// `r := b.Get();` compiled clean, and both the holder and the box disposed the
// widget. MEASURED on the base (the #9683 fix, its direct parent): every
// rejection row below compiled clean and, under ASan, reported a
// heap-use-after-free (200 iterations, so the admitted program cannot pass by
// luck).
//
// THE FIX lets the call face read row 5 off the call's RESULT type: a class
// or interface substitution is a borrow; a value or runtime-managed
// substitution (`Box<int>`) is not, and `owned T` stays row 1.
//
// FAIL-WITHOUT / PASS-WITH. Every rejection row is RED on the base. The one
// control is GREEN on both arms; it is red under the plausible wrong fix that
// classifies every bare-`T` call as a borrow regardless of the substitution
// or of the `owned` marker.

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

const char* kFieldNeedle = "a borrow cannot be stored into an `owned` field";
const char* kParamNeedle =
    "a borrow cannot be passed where an `owned` value is required";

// `Box<T>.Get(): T` / `GetN(): T?` are row 5 (the receiver is the potential
// source); `IGet<T>.Get(): T` is row 5 at an interface declaration, which a
// dispatched call classifies at (§28.3.5 *Inheritance*).
const std::string kPrelude = R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Box<T>
  private owned v: T;
  public constructor(owned v: T)
    this.v := v;
  end constructor;
  public method Get(): T => v;
  public method GetN(): T? => v;
end Box;
public interface IGet<T>
  method Get(): T;
end IGet;
public class WBox: IGet<Widget>
  private owned w: Widget := new Widget();
  public method Get(): Widget => w;
end WBox;
)BZL";

void expectRejected(const std::string& program, const char* needle) {
    auto r = runAot(kPrelude + program);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
}

}  // namespace

// The issue's repro, verbatim but for the loop count: `r := b.Get();` in a
// method. REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           issue_repro_owned_field_assignment_rejected_28_6) {
    expectRejected(R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Set(b: Box<Widget>)
    r := b.Get();
  end Set;
end Holder;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var b := new Box<Widget>(new Widget());
      using var h := new Holder();
      h.Set(b);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// The constructor-body spelling of the same store. REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           constructor_body_owned_field_store_rejected_28_6) {
    expectRejected(R"BZL(
public class Holder
  private owned r: Widget;
  public constructor(b: Box<Widget>)
    r := b.Get();
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var b := new Box<Widget>(new Widget());
      using var h := new Holder(b);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// The nullable declared return `T?`, force-unwrapped (§17.8). REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           force_unwrapped_nullable_bare_t_rejected_28_6) {
    expectRejected(R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Set(b: Box<Widget>)
    r := b.GetN()!;
  end Set;
end Holder;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var b := new Box<Widget>(new Widget());
      using var h := new Holder();
      h.Set(b);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// A DISPATCHED call through `IGet<Widget>`: classified at the interface's
// bare-`T` declaration (§28.3.5 *Inheritance*). REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           interface_bare_t_dispatch_rejected_28_6) {
    expectRejected(R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Set(g: IGet<Widget>)
    r := g.Get();
  end Set;
end Holder;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var b := new WBox();
      using var h := new Holder();
      h.Set(b);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// A STATIC generic callee (`Pick<U>(a: U, b: U): U`): row 5's "as instance"
// cell, the potential source set being its parameters. REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           static_generic_bare_t_rejected_28_6) {
    expectRejected(R"BZL(
public class Util
  public static method Pick<U>(a: U, b: U): U => a;
end Util;
public class Holder
  private owned r: Widget? := null;
  public method Set(x: Widget, y: Widget)
    r := Util.Pick<Widget>(x, y);
  end Set;
end Holder;
public class Program
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var x := new Widget();
      using var y := new Widget();
      using var h := new Holder();
      h.Set(x, y);
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// The `owned`-PARAMETER face of row 5 (`Take(b.Get())`, the #9683 sink).
// REJECTED.
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           owned_parameter_bare_t_rejected_28_8) {
    expectRejected(R"BZL(
public class Program
  static method Take(owned w: Widget)
    w.Dispose();
  end Take;
  public static method Main(): int
    for var i in 0 ..< 200 do
      using var b := new Box<Widget>(new Widget());
      Take(b.Get());
    end for;
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
)BZL",
                   kParamNeedle);
}

// THE CONTROL — row 1 at a generic class (`Mk<T>.Make(owned v: T): owned T`)
// and a VALUE substitution of row 5 (`Box<int>.Get()` into a plain `int`
// field): both stay admitted, before and after the fix. 200 iterations under
// the checked AOT oracle (ASan, LSan at exit).
BEZEL_TEST(owned_sink_bare_t_call_borrow_9684,
           owned_t_and_value_substitution_admitted_28_3_5_row_1) {
    auto r = runAotChecked(kPrelude + R"BZL(
public class Mk<T>
  public method Make(owned v: T): owned T => v;
end Mk;
public class Holder
  private owned r: Widget? := null;
  private n: int := 0;
  public method Set(b: Mk<Widget>, ib: Box<int>)
    r := b.Make(new Widget());
    n := ib.Get();
  end Set;
  public method Sum(): int => n + r!.N;
end Holder;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var b := new Mk<Widget>();
      using var ib := new Box<int>(3);
      using var h := new Holder();
      h.Set(b, ib);
      t := t + h.Sum();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2000\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
