// fix #9395 (§28.5 / §28.6 / §28.3.4, v0.360): an `owned` field's
// DECLARATION initializer is an OWNED storage position — the containing
// object disposes the value when it is disposed (§28.5) — so a BORROW stored
// there is disposed TWICE: once by the field's owner and once by the borrow's
// real owner. §28.6 states the rule outright: "A **borrow** stored into an
// owned location — an `owned` field, an owning-collection slot, or an
// owned-state binding — is an **error**".
//
// THE DEFECT. The CONSTRUCTOR-BODY spelling (`r := S.P;`) was already
// refused — `handleOwnedFieldAssignment` reports "a borrow cannot be stored
// into an `owned` field" — but the DECLARATION spelling
// (`private owned r: Widget := S.P;`) never reached that authority:
// `checkFieldInitializer`'s `owned` arm returned before any borrow check, so
// the program compiled clean and the holder's disposal freed the value its
// real owner still held. The issue's repro is an ASan heap-use-after-free:
// the static `s` was freed by `Holder`'s disposal and then read by `S.P.N`.
//
// THE FIX. The initializer is routed through the SAME classifier
// (`ownedArgSourceIsBorrow`) and the SAME diagnostic wording
// (`ownedFieldBorrowStoreDiagnostic`, now shared by both positions), so the
// two spellings of the ONE §28.6 rule cannot drift apart.
//
// §28.3.4's producers table is what makes these initializers borrows:
// "Static property access `T.P` (class-typed result) | Borrowed (source: the
// declaring type's static storage)", "Field access `obj.f` … | Borrowed
// (source: `obj`)", "Property access `obj.P` (instance getter) | Borrowed
// (source: `obj`)".
//
// THE CONTROL is the ADMITTED twin: `private owned r: Widget := new Widget();`
// — an owned production, admitted before the fix and admitted after it, with
// a 200-iteration loop and the leak check so the legal path cannot regress
// into a leak.
//
// FAIL-WITHOUT / PASS-WITH. The four rejection rows are RED on the base
// (r30-c1 @ 074c06533): the programs COMPILED CLEAN (no diagnostic), so the
// "failed at compile time" and "the diagnostic says …" assertions both fail.
// The control row is GREEN on both arms (it is the positive control that
// shows the shape is genuinely admitted, not rejected for an unrelated
// reason).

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

// The ONE wording of the rule, shared by the constructor-body store and the
// declaration initializer: the same text, so the two spellings of the ONE
// §28.6 rule cannot drift apart.
const char* kBorrowStoreNeedle =
    "a borrow cannot be stored into an `owned` field";

// The clause that names the legal producers, so a reworded diagnostic that
// drops the remedy is caught too.
const char* kRemedyNeedle =
    "store an owned value with `new`, `move`, an owned-returning call, or a "
    "consumed `owned` parameter";

// The issue's literal repro (#9395), verbatim: a static property lends the
// static `s`; the `owned` field's declaration initializer stores that borrow;
// the holder's disposal frees it; the program then reads the freed value.
const char* kIssueRepro9395 = R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class S
  private static readonly s: Widget := new Widget();
  public static property P: Widget => s;
end S;
public class Holder
  private owned r: Widget := S.P;
end Holder;
public class Program
  static method Run()
    using var h := new Holder();
  end Run;
  public static method Main(): int
    Run();
    Console.WriteLine(S.P.N);
    return 0;
  end Main;
end Program;
)BZL";

// The ADMITTED twin: the same field, initialized from an OWNED production.
// 200 iterations, so the field's own disposal runs 200 times and a leak (or a
// double free) in the legal path cannot hide under the sanitizer's noise.
const char* kOwnedNewTwin9395 = R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Holder
  private owned r: Widget := new Widget();
  public method N(): int
    return r.N;
  end N;
end Holder;
public class Program
  public static method Main(): int
    var total: int := 0;
    for var i in 0..<200 do
      using var h := new Holder();
      total := total + h.N();
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
)BZL";

// The refusal, with the precise diagnostic.
void expectBorrowStoreRejected9395(const std::string& src) {
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBorrowStoreNeedle));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRemedyNeedle));
}

}  // namespace

// The issue's own repro: a STATIC PROPERTY read stored into an `owned`
// field's declaration initializer. REJECTED.
BEZEL_TEST(owned_field_initializer_borrow_9395,
           issue_repro_static_property_read_rejected_28_6) {
    expectBorrowStoreRejected9395(kIssueRepro9395);
}

// A static property read of ANOTHER class's own static storage — the same
// §28.3.4 "Static property access `T.P`" row, read through a different
// type. REJECTED.
BEZEL_TEST(owned_field_initializer_borrow_9395,
           static_property_read_other_type_rejected_28_6) {
    expectBorrowStoreRejected9395(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Registry
  private static readonly one: Widget := new Widget();
  public static property Current: Widget => one;
end Registry;
public class Holder
  private owned r: Widget := Registry.Current;
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder();
    Console.WriteLine(Registry.Current.N);
    return 0;
  end Main;
end Program;
)BZL");
}

// An INSTANCE FIELD read — §28.3.4's "Field access `obj.f` | Borrowed
// (source: `obj`)" row — stored into an `owned` field's declaration
// initializer. The field's owner disposes the value, and the instance that
// owns it disposes it too. REJECTED.
BEZEL_TEST(owned_field_initializer_borrow_9395,
           instance_field_read_rejected_28_6) {
    expectBorrowStoreRejected9395(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Src
  public w: Widget;
  public constructor(w: Widget)
    this.w := w;
  end constructor;
end Src;
public class S
  public static readonly src: Src := new Src(new Widget());
end S;
public class Holder
  private owned r: Widget := S.src.w;
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder();
    return 0;
  end Main;
end Program;
)BZL");
}

// The ADMITTED twin — the ONE control. `new Widget()` is an owned production
// (§28.3.4's "new T(...) | Owned"), so the field owns it and disposes it
// when the holder is disposed: admitted before the fix and admitted after
// it, with the program running 200 iterations under the checked AOT oracle
// (ASan over the generated module, LSan at exit) so the legal path cannot
// regress into a leak or a double free.
BEZEL_TEST(owned_field_initializer_borrow_9395,
           owned_new_initializer_admitted_28_5) {
    auto r = runAotChecked(kOwnedNewTwin9395);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// A STATIC read stored into an `owned` field's declaration initializer, in a
// class that shares a NAME with ANOTHER class's primary-constructor
// parameter. The static is a borrow (§28.3.4's static-storage row: the
// source is the declaring type's static storage, and §28.6's bullet names a
// static field read as a borrow), so the initializer is REFUSED.
//
// This row pins the SCOPE of the primary-constructor seed: only the
// DECLARING class's parameters may be seeded. The classifier's tracked-binding
// lookup falls back to a NAME scan over the table when the resolved symbol is
// not in it, so a seed from another class whose parameter shares a name with
// the symbol this initializer actually reads would answer that read with the
// wrong state — and the two spellings of the ONE §28.6 rule would disagree
// (the constructor-body twin `r2 := w;` is refused; the declaration spelling
// was accepted). MEASURED on this lane's tip before the restriction: the
// program below compiled CLEAN.
//
// RED on the base too: the base accepts a borrow in an `owned` field's
// declaration initializer (that is the defect this suite pins).
BEZEL_TEST(owned_field_initializer_borrow_9395,
           static_read_with_a_foreign_same_named_primary_param_rejected_28_6) {
    expectBorrowStoreRejected9395(R"BZL(
module P;
public class Widget
  public N: int;
  public constructor()
    N := 7;
  end constructor;
end Widget;
public class Other(owned w: Widget)
  private owned r: Widget := w;
end Other;
public class Holder
  private static readonly w: Widget := new Widget();
  private owned r2: Widget := w;
end Holder;
public class Program
  public static method Main(): int
    using var o := new Other(new Widget());
    using var h := new Holder();
    return 0;
  end Main;
end Program;
)BZL");
}
