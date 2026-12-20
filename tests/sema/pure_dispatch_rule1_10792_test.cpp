// fix #10792 (spec §22.15 rule 1 "Checking and dispatch", §22.15
// "Properties, indexers, accessors", §11.2, stdlib §4.1, v0.363): §22.15
// rule 1 — "Purity is never dropped" — was enforced for the METHOD shape only.
//
// WHAT THE DEFECT WAS. §22.15 rule 1 has two halves:
//
//   "An `override` of a pure member must itself be declared `pure`, and a
//    class member implementing a pure interface member must be declared
//    `pure`; omission is a compile error at the override or implementation."
//
// The compiler had a site for the interface-METHOD half and a site for the
// OVERRIDE half, and both read the PROPERTY-LEVEL `pure` modifier only:
//   * a class implementing `pure readonly property Count: int;` with a
//     non-pure property compiled CLEAN;
//   * a class implementing `pure readonly property [i: int]: T;` with a
//     non-pure indexer compiled CLEAN;
//   * the ACCESSOR-level spelling §22.15 gives a read-write block-form
//     property (`property P: T { pure get => …; set => …; }`) was invisible
//     on BOTH sides — an interface that declared it, and a base class that
//     declared it and was overridden non-pure, both compiled CLEAN;
//   * the BUILT-IN interface heads were not consulted at all: stdlib §4.1
//     declares `IReadOnlyCollection<T>.Count` as `pure readonly property
//     Count: int;`, and a class listing that head and implementing `Count`
//     with a non-pure property compiled CLEAN.
//
// The consequence is the hole §22.15's own soundness sentence names:
// "Admission therefore implies that every dynamic target of the dispatched
// call is a checked pure body" — a call dispatched through the interface's
// static type could reach a body that is not a pure body at all.
//
// MEASURED on the base (r30-c1): every rejection row below COMPILES CLEAN
// (no diagnostic at all). With the fix each is refused at the implementing
// member, with §22.15's own wording.
//
// The rows below are the REJECTION side. The ADMITTING side — a class that
// DOES declare the implementing member `pure` — is the suite's boundary
// control at the end (the one check a corpus case cannot express:
// `assertNoLeak` over a 200x loop, with the ASan leg), and the lane's
// corpus-candidate directory carries the remaining admitting twins.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S REPRO, verbatim (issue #10792). A user interface declares a
// `pure readonly property Count: int;` and the class implementing it omits
// `pure`.
//
// On the base this program COMPILES CLEAN (no diagnostic at all).
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           iface_pure_property_impl_must_be_pure_spec_22_15) {
    auto r = runAot(R"(
module P;
public interface IPure
  pure readonly property Count: int;
end IPure;
public class C: IPure
  public property Count: int => 0;
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IPure` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "purity is never dropped"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE INDEXER SHAPE. §23.4: an indexer is a property whose name is replaced
// by `[parameters]` — so §22.15 rule 1 covers it exactly as it covers a
// named property. An indexer has no name to report, so the diagnostic names
// the member SHAPE instead.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           iface_pure_indexer_impl_must_be_pure_spec_22_15) {
    auto r = runAot(R"(
module P;
public interface IPure
  pure readonly property [i: int]: int;
end IPure;
public class C: IPure
  public property [i: int]: int => 0;
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "the indexer implements the pure indexer member of interface "
           "`IPure` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "purity is never dropped"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE ACCESSOR-LEVEL SPELLING on the INTERFACE side. §22.15 "Properties,
// indexers, accessors": "interfaces declare `pure readonly property P: T;`,
// `pure method …;`, and `pure get;` accessor forms". The `pure get;` form
// was invisible to the rule-1 check (it read the property-level modifier
// only), so an interface that declared it and a class that implemented it
// non-pure compiled CLEAN.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           iface_pure_get_accessor_impl_must_be_pure_spec_22_15) {
    auto r = runAot(R"(
module P;
public interface IPure
  property Count: int
    pure get;
  end Count;
end IPure;
public class C: IPure
  public property Count: int => 0;
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IPure` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "purity is never dropped"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE OVERRIDE HALF, accessor-level. §22.15 rule 1's first clause: "An
// `override` of a pure member must itself be declared `pure`". The base
// declares its getter pure at the ACCESSOR level (`pure get`), the override
// drops it — and the override site read the property-level modifier only,
// so the base's `pure get` was not recognised as "a pure member" at all.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           override_of_pure_get_base_must_be_pure_spec_22_15) {
    auto r = runAot(R"(
module P;
public class Base
  public virtual property Count: int
    pure get => 0;
  end Count;
end Base;
public class Derived: Base
  public override property Count: int => 1;
end Derived;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "override of pure member `Count` must be declared `pure`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "purity is never dropped"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE BUILT-IN HEAD. stdlib §4.1 declares
//
//   public interface IReadOnlyCollection<out T>: IEnumerable<T>
//     pure readonly property Count: int;
//   end IReadOnlyCollection;
//
// so `Count` is a `pure`-declared member of a BUILT-IN interface, and §22.15
// rule 1 makes it an obligation of every class that lists the head (or any
// head extending it — `IReadOnlyList<T>`, `ICollection<T>`, `IList<T>`,
// `IOwningCollection<T>`, `IOwningList<T>`).
//
// The built-in head has NO user declaration — the DECLARATION-LESS path had
// no member to read the obligation from, so the class implemented the
// head's `Count` with a non-pure property and compiled CLEAN.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           builtin_head_pure_count_impl_must_be_pure_spec_4_1) {
    auto r = runAot(R"(
module P;
public class MyColl: IReadOnlyCollection<int>
  public property Count: int => 0;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end MyColl;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IReadOnlyCollection` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "purity is never dropped"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE GENERIC INTERFACE. §22.15 rule 1 is a property of the interface
// member's DECLARATION, so it holds at every instantiation: a generic class
// `C<T>: IG<T>` implementing `IG<T>`'s `pure` property non-pure is refused
// at the implementing member (the generic-obligation arm of the check, which
// substitutes `T` for the type compare but not for purity).
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           generic_iface_pure_property_impl_must_be_pure_spec_22_15) {
    auto r = runAot(R"(
module P;
public interface IG<T>
  pure readonly property Count: int;
  method Get(): T;
end IG;
public class C<T>: IG<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property Count: int => 1;
  public method Get(): T => _v;
end C;
public class Program
  public static method Main(): int
    var c: IG<int> := new C<int>(3);
    return c.Count;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IG` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE INHERITED IMPLEMENTATION. §11.2: a class implements an interface by
// its public members, inherited ones included — so `D: B, IPure` whose
// `Count` is B's NON-pure property implements `IPure.Count` with a non-pure
// member, and §22.15 rule 1 refuses it "at the … implementation" (B's
// member). Bezel has no explicit-implementation spelling (§11.2: "A class
// implements an interface implicitly"), so the inherited member is the
// other implementation channel besides the class's own declaration.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           inherited_nonpure_impl_of_pure_iface_property_rejected_spec_22_15) {
    auto r = runAot(R"(
module P;
public interface IPure
  pure readonly property Count: int;
end IPure;
public class B
  public property Count: int => 0;
end B;
public class D: B, IPure
end D;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IPure` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE BUILT-IN HEAD REACHED THROUGH ITS CLOSURE. `IList<T>` extends
// `IReadOnlyList<T>` and `ICollection<T>`, both of which extend
// `IReadOnlyCollection<T>` (stdlib §4.1), so a class listing `IList<int>`
// owes `IReadOnlyCollection<T>`'s pure `Count`; the report names the
// DECLARING head.
//
// On the base this program COMPILES CLEAN.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           builtin_ilist_head_pure_count_impl_must_be_pure_spec_4_1) {
    auto r = runAot(R"(
module P;
import System;
public class MyList: IList<int>
  private _a: Array<int>;
  public constructor() _a := []; end constructor;
  public property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: int) _a.Add(item); end Add;
  public method Clear() end Clear;
  public method Contains(item: int): bool => true;
  public method Remove(item: int): bool => false;
  public method Insert(index: int, item: int) end Insert;
  public method GetEnumerator(): owned IEnumerator<int> => _a.GetEnumerator();
end MyList;
public class Program
  public static method Main(): int
    using var l: MyList := new MyList();
    return l.Count;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "property `Count` implements the pure member `Count` of interface "
           "`IReadOnlyCollection` and must be declared `pure`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE ADMITTING SIDE — the boundary control. A user interface declares a
// `pure readonly property Count: int;` and the class implements it WITH
// `pure`, so it compiles, RUNS, and is leak-free over a 200x loop.
//
// The read goes through the INTERFACE view (the `IPure`-typed variable),
// which is the shape the rule is about: the dispatched call reaches the
// class's member.
//
// This row is GREEN on the base and on the fix; it is the suite's boundary
// control, and it is the check a corpus case cannot express (`assertNoLeak`
// over a loop, with the ASan leg). It is RED under a plausible wrong fix —
// one that refuses EVERY implementation of a pure interface member (e.g. by
// reading the implementing side's purity off the wrong channel, so that a
// property-level `pure` is not seen).
//
// 200 rounds x 7 = 1400; 1400 mod 251 = 145.
// ===========================================================================
BEZEL_TEST(pure_dispatch_rule1_10792,
           iface_pure_property_impl_pure_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module P;
public interface IPure
  pure readonly property Count: int;
end IPure;
public class C: IPure
  public pure property Count: int => 7;
end C;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      var c: IPure := new C();
      total := total + c.Count;
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 145);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    assertNoLeak(r);
}
