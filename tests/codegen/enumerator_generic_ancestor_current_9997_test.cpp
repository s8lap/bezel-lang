// Regression tests for issue #9997 -- a NON-VIRTUAL `T`-typed `Current` on the
// GENERIC ANCESTOR (`AbsG<T>`, `Mid: AbsG<long>`) kept the class out of the
// checked enumerator set, so the object reached the #9908 trap ("enumerator
// object of a class this IEnumerable<T> view or for-in was not compiled to
// drive") in a single-module program.
//
// WHAT THE DOCUMENTS REQUIRE: spec §29.2 (v0.361): every enumerator object
// `IEnumerable<T>.GetEnumerator` returns is driven; stdlib §5 says the same of the
// `IEnumerable<T>` view. Spec §14.1 / §14.2: a member inherited from a
// generic base runs at the bindings the subclass's base clause fixes
// (`Mid: AbsG<long>` fixes `T := long`), so the inherited `Current` is a
// `long` there, not the erased template's placeholder.
//
// THE DEFECT: the #9937 fix admits a non-generic class with closed generic
// ancestors as an `isA` root of the checked set, but it filtered the roots by
// `currentTy(c) != elemTy` -- and `currentTy` read the `Current` type off the
// ERASED template (`T` -> the i32 placeholder), so a `T`-typed `Current`
// never matched the element type (`long` -> i64). The class was neither an arm
// nor a root, and the object trapped. THE FIX: the `Current` of a generic
// ancestor is read at the class's OWN closed ancestor bindings
// (`accessorAncestorGenericSubst`), the same substitution the specialized
// accessor and method are built under.
//
// Every row is RED on the base (r30-c1 @ ea76953c7, the #9935 / #9838 / #9937
// fixes included): exit 134 with the #9908 assertion.
//
// ROWS
//   Row 1 -- the ISSUE'S OWN REPRO: `Current: T` on `AbsG<T>`, `Mid: AbsG<long>`,
//            `Leaf<int>: Mid`, returned through a helper whose declared return
//            names only `AbsG<long>`, 200x (the leak loop).
//   Row 2 -- the `T = string` TWIN, under the ASan/LSan net (`runAotChecked`):
//            a `string` element is a REFERENCE, so the erased template's
//            i32 placeholder is not even the right width.
//   Row 3 -- the VIRTUAL spelling of the same declaration: the class is driven
//            through the vtable slot of the specialized accessor instead of
//            the direct call, so the row pins that spelling too.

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

// The ISSUE'S OWN REPRO, verbatim from #9997, with the 200x loop the issue
// carries: `Mid` is driven as the root of the checked set, `Leaf<int>` as an
// `isA` of it, and both run the `AbsG<long>` members.
void expectClean(const std::string& program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The same shape under the ASan/LSan net: the enumerators allocate (the
// `string` element is a reference), so the row also pins that the driven
// `Current` leaks nothing.
void expectCleanChecked(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro, 200x with the sum checked each round.
BEZEL_TEST(enumerator_generic_ancestor_current_9997,
           non_virtual_t_typed_current_on_generic_ancestor_200x) {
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
public class Leaf<U>: Mid
  public constructor(t: long) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method Mk1(): owned AbsG<long>
    return new Leaf<int>(7000000000L);
  end Mk1;
  public virtual method GetEnumerator(): owned IEnumerator<long>
    if _k = 0 then return new Mid(5000000000L); end if;
    return Mk1();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      line := "";
      for var k in 0..<2 do
        using var d := new Src(k);
        var n: long := 0;
        for var x in d do n := n + x; end for;
        line := line + n.ToString() + " ";
      end for;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        "10000000000 14000000000 \n");
}

// The `T = string` twin: the same declaration, a REFERENCE element type, so
// the erased template's placeholder is not even the right width. Under the
// ASan/LSan net the driven `Current` must leak nothing either.
BEZEL_TEST(enumerator_generic_ancestor_current_9997,
           non_virtual_t_typed_current_on_generic_ancestor_string_200x) {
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
public class Leaf<U>: Mid
  public constructor(t: string) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<string>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method Mk1(): owned AbsG<string>
    return new Leaf<int>("zz");
  end Mk1;
  public virtual method GetEnumerator(): owned IEnumerator<string>
    if _k = 0 then return new Mid("mm"); end if;
    return Mk1();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      line := "";
      for var k in 0..<2 do
        using var d := new Src(k);
        var last := "";
        for var x in d do last := x; end for;
        line := line + last + " ";
      end for;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        "mm zz \n");
}

// The VIRTUAL spelling of the same declaration: `Current: T` declared
// `virtual` on the generic ancestor. The class is then driven through the
// vtable slot (the specialized accessor installed in `AbsG<long>`'s vtable)
// instead of the direct call to the accessor built at the ancestor bindings.
BEZEL_TEST(enumerator_generic_ancestor_current_9997,
           virtual_t_typed_current_on_generic_ancestor_200x) {
    expectClean(R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<long>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public virtual property Current: T => _t;
end AbsG;
public class Mid: AbsG<long>
  public constructor(t: long) base(t); end constructor;
end Mid;
public class Leaf<U>: Mid
  public constructor(t: long) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method Mk1(): owned AbsG<long>
    return new Leaf<int>(7000000000L);
  end Mk1;
  public virtual method GetEnumerator(): owned IEnumerator<long>
    if _k = 0 then return new Mid(5000000000L); end if;
    return Mk1();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      line := "";
      for var k in 0..<2 do
        using var d := new Src(k);
        var n: long := 0;
        for var x in d do n := n + x; end for;
        line := line + n.ToString() + " ";
      end for;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        "10000000000 14000000000 \n");
}
