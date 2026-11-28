// fix #9695 (§28.3.4 / §28.3.5 row 4 / §28.6, stdlib §2.16, v0.360): the
// BUILTIN face of #9550. A call to a stdlib member whose declared return is a
// plain (non-`owned`) class type is a BORROW, so storing its result into an
// `owned` field (or an owning inline-array slot, or passing it to an `owned`
// parameter) is the §28.6 / §28.8 borrow-store error.
//
// §28.3.4 *Producers* (v0.360): "Any **call** — instance, static, or
// extension method, or a function-value invocation | Classified by the
// announcement table below … A plain concrete class or interface type →
// **Borrowed** (row 4: instance — source the receiver …)". §28.3.5 row 4:
// "Instance callee: Borrow, source = the receiver". Stdlib §2.16 declares
// `Shared<T>.Get(): T` ("borrow of the underlying value"); §4.9
// `GetOrNull(key: K): V?`; §4.11 `Peek(): T`.
//
// §28.6: "A **borrow** stored into an owned location — an `owned` field, an
// owning-collection slot, or an owned-state binding … — is an **error** …:
// the location's holder would dispose a value it does not own."
//
// THE DEFECT. #9550's `callResultIsAnnouncedBorrow` classified only a user
// method (a `MethodDecl`) or a function value; a builtin callee fell through
// to `false`, so `r := sh.Get();` into an `owned` field compiled clean and,
// under ASan, the holder and the `Shared` handle both disposed the payload:
// heap-use-after-free (the issue's repro, 200 iterations). The user-method
// twin was already refused.
//
// THE FIX consults the stdlib's positive borrow list
// (`isBuiltinBorrowReturningCall`, the list #9711 introduced) for a builtin
// callee, then the same `producerState` / class-type gates as a user call.
//
// FAIL-WITHOUT / PASS-WITH. Every rejection row compiled clean on the base;
// the one control (owned-returning builtins) is green on both arms.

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
const char* kSlotNeedle = "a borrow cannot be stored into an owning array slot";
const char* kParamNeedle =
    "a borrow cannot be passed where an `owned` value is required";

const std::string kPrelude = R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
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
}

}  // namespace

// The issue's repro, VERBATIM (200 iterations). MEASURED on the base: compiled
// clean and ran into an ASan heap-use-after-free. REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           issue_repro_shared_get_constructor_rejected_28_6) {
    expectRejected(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Holder
  private owned r: Widget? := null;
  public constructor()
    using var sh := new Shared<Widget>(new Widget());
    r := sh.Get();
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var i := 0;
    while i < 200 do
      using var h := new Holder();
      i += 1;
    end;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL",
                   kFieldNeedle);
}

// A method body (not a constructor), the handle a parameter. REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_method_body_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Set(sh: Shared<Widget>)
    r := sh.Get();
  end Set;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// `this.r :=` spelling. REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_this_field_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget?;
  public constructor(sh: Shared<Widget>)
    this.r := sh.Get();
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// The field DECLARATION initializer (#9395's arm). REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_declaration_initializer_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget := Holder.Shr().Get();
  public static method Shr(): Shared<Widget> => new Shared<Widget>(new Widget());
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// §28.6's "owning-collection slot": an owning inline-array slot. REJECTED
// with the slot wording.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_owning_inline_array_slot_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  public constructor(sh: Shared<Widget>)
    var a: [2 owned]Widget? := [new Widget(), new Widget()];
    a[0] := sh.Get();
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kSlotNeedle);
}

// The same store inside a lambda body (the lambda pre-pass classifier).
// REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_lambda_body_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public method Go(sh: Shared<Widget>)
    var f := lambda(): int => do
      r := sh.Get();
      return 0;
    end;
    var z := f();
  end Go;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// Another stdlib borrow-returning member, stdlib §4.9
// `OwningDictionary.GetOrNull(key): V?` ("borrow of the stored value"). The
// dictionary keeps owning the value. REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           owning_dictionary_getornull_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public constructor(d: OwningDictionary<string, Widget>)
    r := d.GetOrNull("k");
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// Stdlib §4.11 `OwningStack.Peek(): T` ("borrow of top element"); the
// receiver-gated `Pop` of the OWNING stack is `owned` and stays admitted
// (see the control below). REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           owning_stack_peek_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public constructor(st: OwningStack<Widget>)
    r := st.Peek();
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// A conditional whose value arm is the builtin borrow and whose other arm is
// `null` (K7.5 absorbs it). REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_conditional_or_null_rejected_28_6) {
    expectRejected(kPrelude + R"BZL(
public class Holder
  private owned r: Widget? := null;
  public constructor(sh: Shared<Widget>, c: bool)
    r := (if c then sh.Get() else null);
  end constructor;
end Holder;
)BZL" + kMainNoHolder,
                   kFieldNeedle);
}

// The §28.8 face of the same row, reached through #9683's use of the same
// classifier: a builtin borrow passed to an `owned` parameter. REJECTED.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           shared_get_to_owned_parameter_rejected_28_8) {
    expectRejected(kPrelude + R"BZL(
public class Sink
  public static method Take(owned w: Widget)
  end Take;
end Sink;
public class Program
  public static method Main(): int
    using var sh := new Shared<Widget>(new Widget());
    Sink.Take(sh.Get());
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZL",
                   kParamNeedle);
}

// THE CONTROL — builtins whose stdlib return is `owned` are OWNED
// productions (§28.3.5 row 1): `OwningStack.Pop()` (§4.11), `OwningQueue
// .Dequeue()`, `Shared<T>.Clone()` / `Downgrade()` (§2.16), and a user method
// named `Get` that returns `owned`. Stored into `owned` fields, 200
// iterations under the checked AOT oracle. Red under a wrong fix that
// classifies every builtin whose name is on the borrow list (`Get`, `Pop`, …)
// as a borrow without the receiver / `owned` gating.
BEZEL_TEST(owned_field_builtin_call_borrow_9695,
           owned_returning_builtins_admitted_28_3_5_row_1) {
    auto r = runAotChecked(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Maker
  public method Get(): owned Widget => new Widget();
end Maker;
public class Holder
  private owned a: Widget? := null;
  private owned b: Widget? := null;
  private owned c: Shared<Widget>;
  private owned d: Weak<Widget>;
  private owned e: Widget? := null;
  public constructor()
    using var st := new OwningStack<Widget>();
    st.Push(new Widget());
    a := st.Pop();
    using var q := new OwningQueue<Widget>();
    q.Enqueue(new Widget());
    b := q.Dequeue();
    using var sh := new Shared<Widget>(new Widget());
    c := sh.Clone();
    d := sh.Downgrade();
    using var m := new Maker();
    e := m.Get();
  end constructor;
  public method N(): int => a!.N + b!.N + c.Get().N + e!.N;
end Holder;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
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
    BEZEL_EXPECT_EQ(r.stdoutText, "5600\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
