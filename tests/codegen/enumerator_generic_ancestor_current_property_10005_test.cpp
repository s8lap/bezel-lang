// Regression tests for issue #10005 -- a `Current` declared on a GENERIC
// ANCESTOR (`AbsG<T>`, `Mid: AbsG<long>`) was read at the ERASED template, so
// the element read as `0` with exit 0 and no diagnostic.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 (v0.361): a member
// inherited from a generic base runs at the bindings the subclass's base
// clause fixes (`Mid: AbsG<long>` fixes `T := long`), so the inherited
// `Current` is a `long` there, not the erased template's placeholder.
// Spec §29.2 / stdlib §5: the enumerator's `Current` is what the consumer
// reads.
//
// THE SPELLING (fix #11133, §11.2, v0.377): `IEnumerator<T>` declares
// `readonly property Current: T` (§29.1), and §11.2 (v0.377) says "a method
// `Current()` does not implement the `Current` of `IEnumerator<T>`". So the
// rows below spell `Current` as the PROPERTY the enumerator protocol names
// -- the METHOD spelling this file used to run is REFUSED by §11.2 (the
// class lists the head, and the head's `Current` is a property); the
// mechanism the rows pin -- the member's type read at the class's OWN closed
// ancestor bindings -- is the one the issue is about.
//
// THE DEFECT. `possibleEnumeratorClasses`'s `currentTy` -- the ADMISSION test
// of the checked enumerator set -- read the `Current` METHOD's type off the
// ERASED template (`methodFns_.find(ms)`), whose return type is the `i32`
// placeholder (`T -> i32`). A `T`-typed `Current` therefore never matched the
// element type (`long` -> i64): the class was neither an arm nor a root of the
// checked set, and the object was driven through the erased template's own
// members -- the erased LAYOUT as well as the erased width (MEASURED on the
// base arm: the erased `MoveNext` incremented the ERASED `_i` slot, which in
// the object's real layout is the low half of the specialized `_t`, and the
// erased `Current` read padding, deterministically 0 from `calloc`).
//
// THE FIX: the `Current` of a generic ancestor is read at the class's OWN
// closed ancestor bindings (`accessorAncestorGenericSubst`), the same
// substitution the specialized member is built under -- so the admission test
// and the callee (`enumeratorRootCallees`, #9937) agree.
//
// Every row is RED on the base (r30-c1 @ 5b1362e98): row 1 read `0` where
// `10000000000` is expected, row 2 died on SIGSEGV (rc 139).
//
// ROWS
//   Row 1 -- the ISSUE'S OWN REPRO: `Current: T` on `AbsG<T>`,
//            `Mid: AbsG<long>`, 200x (the leak loop), on the plain AOT
//            oracle.
//   Row 2 -- the `T = string` TWIN, under the ASan/LSan net
//            (`runAotChecked`): a `string` element is a REFERENCE, so the
//            erased template's i32 placeholder is not even the right width.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The ISSUE'S OWN REPRO, verbatim from #10005, with the 200x loop the leak
// check needs: every round must read the element at the class's closed
// ancestor bindings (`T := long`), so every round's sum is 10000000000.
void expectClean(const std::string& program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The same shape under the ASan/LSan net: the enumerators allocate, so the
// row also pins that the driven `Current` leaks nothing.
void expectCleanChecked(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The expected stdout of a 200-round run: the element value, once per round.
std::string rounds(const std::string& value) {
    std::string out;
    for (int i = 0; i < 200; ++i) out += value;
    out += '\n';
    return out;
}

}  // namespace

// The issue's repro, 200x with the sum checked each round.
BEZEL_TEST(enumerator_generic_ancestor_current_property_10005,
           non_virtual_t_typed_current_property_on_generic_ancestor_200x) {
    expectClean(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;
public class Mid: AbsG<long>
  public constructor(t: long) base(t); end constructor;
end Mid;
public class Src: IEnumerable<long>
  public virtual method GetEnumerator(): owned IEnumerator<long>
    return new Mid(5000000000L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000000 "));
}

// The `T = string` twin: the same declaration, a REFERENCE element type, so
// the erased template's placeholder is not even the right width. Under the
// ASan/LSan net the driven `Current` must leak nothing either.
BEZEL_TEST(enumerator_generic_ancestor_current_property_10005,
           t_typed_current_property_on_generic_ancestor_string_200x) {
    expectCleanChecked(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;
public class Mid: AbsG<string>
  public constructor(t: string) base(t); end constructor;
end Mid;
public class Src: IEnumerable<string>
  public virtual method GetEnumerator(): owned IEnumerator<string>
    return new Mid("mm");
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var last := "";
      for var x in d do last := x; end for;
      line := line + last + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("mm "));
}
