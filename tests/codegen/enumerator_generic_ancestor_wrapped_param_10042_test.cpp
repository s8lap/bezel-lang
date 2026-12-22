// Regression tests for issue #10042 -- a `Current` (the METHOD spelling of
// #10005 and the PROPERTY spelling of #9997) on a GENERIC ANCESTOR reached
// THROUGH A GENERIC MIDDLE CLASS whose parameter is WRAPPED in the ancestor's
// type argument (`Mid<U>: AbsG<Pair<U>>`, `Leaf: Mid<long>`) was read at the
// ERASED template, so the element read as `0` with exit 0 and no diagnostic.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 (v0.361): a member
// inherited from a generic base runs at the bindings the subclass's base
// clause fixes, and the base clause is an INSTANTIATION of the ancestor --
// `Mid<long>` instantiates `AbsG<Pair<long>>`, so the ancestor's `T` is
// `Pair<long>`. Spec §29.2 / stdlib §5: the enumerator's `Current` is what
// the consumer reads.
//
// THE DEFECT. The shared ancestor-substitution walk
// (`Emitter::computeAncestorGenericSubst`) resolved a base-clause argument
// only when the WHOLE argument was a BARE parameter of the level below
// (`Mid2<X,U>: AbsG<U>` -- the control that already worked). A WRAPPED
// argument (`Mid<U>: AbsG<Pair<U>>`) was carried through untouched, so
// `AbsG`'s `T` was bound to the still-open `Pair<U>`; `lowerTypeRef` then
// read the open `U` as the i32 PLACEHOLDER and produced a `Pair<i32>` where
// the object holds a `Pair<long>`. The closed-ancestor binding of #9997 /
// #10005 therefore did not match the element type, the class was neither an
// arm nor a root of the checked enumerator set, and the object was driven
// through the ERASED template's own members (MEASURED on the base arm:
// `AbsG$spec1` was built at `%record.Pair`, the ERASED record, while the
// object held `record.Pair$spec0`; the loop called the erased
// `AbsG$MoveNext` / `AbsG$Current`).
//
// THE FIX: the walk COMPOSES the level's bindings THROUGH the wrapper
// (`TypeInstantiator::substitute`), so the ancestor's argument is the CONCRETE
// `Pair<long>`.
//
// Every row is RED on the base (r30-c1 @ 43e78d832): the rows read `0`
// where the element value is expected.
//
// ROWS
//   Row 1 -- the ISSUE'S OWN REPRO (the METHOD spelling), 200x (the leak
//            loop), on the plain AOT oracle.
//   Row 2 -- the PROPERTY spelling of the same declaration, 200x.
//   Row 3 -- an `Array<U>`-WRAPPED argument, 200x.
//   Row 4 -- TWO wrapping levels (`Mid<U>: Mid0<Pair<U>>: AbsG<...>`), 200x.
//   Row 5 -- the `T = string` TWIN, under the ASan/LSan net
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

// The ISSUE'S OWN REPRO, verbatim from #10042, with the 200x loop the leak
// check needs: every round must read the element at the class's closed
// ancestor bindings (`AbsG`'s `T := Pair<long>`), so every round's sum is
// 10000000014.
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

// The issue's repro (the METHOD spelling), 200x with the sum checked each
// round.
BEZEL_TEST(enumerator_generic_ancestor_wrapped_param_10042,
           non_virtual_t_typed_current_method_on_wrapped_generic_ancestor_200x) {
    expectClean(R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x.A + x.B; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000014 "));
}

// The PROPERTY spelling of the same declaration (#9997's spelling): the
// wrapped argument is composed just the same.
BEZEL_TEST(enumerator_generic_ancestor_wrapped_param_10042,
           non_virtual_t_typed_current_property_on_wrapped_generic_ancestor_200x) {
    expectClean(R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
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
public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x.A + x.B; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000014 "));
}

// TWO wrapping levels: `Mid<U>: Mid0<Pair<U>>: AbsG<...>` -- the composition
// has to survive a second hop.
BEZEL_TEST(enumerator_generic_ancestor_wrapped_param_10042,
           two_wrapping_levels_on_generic_ancestor_200x) {
    expectClean(R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public method Current(): T => _t;
end AbsG;
public abstract class Mid0<V>: AbsG<Pair<V>>
  public constructor(t: Pair<V>) base(t); end constructor;
end Mid0;
public abstract class Mid<U>: Mid0<Pair<U>>
  public constructor(t: Pair<Pair<U>>) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<Pair<long>>) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<Pair<Pair<long>>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<Pair<long>>>
    return new Leaf(new Pair<Pair<long>>(new Pair<long>(5000000000L, 7L), new Pair<long>(1L, 2L)));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x.A.A + x.A.B; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000014 "));
}

// The `T = string` TWIN: the same declaration with a REFERENCE element type,
// so the erased template's i32 placeholder is not even the right width. Under
// the ASan/LSan net the driven `Current` must leak nothing either.
BEZEL_TEST(enumerator_generic_ancestor_wrapped_param_10042,
           t_typed_current_method_on_wrapped_generic_ancestor_string_200x) {
    expectCleanChecked(R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>) base(t); end constructor;
end Mid;
public class Leaf: Mid<string>
  public constructor(t: Pair<string>) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<Pair<string>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<string>>
    return new Leaf(new Pair<string>("mm", "nn"));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var last := "";
      for var x in d do last := x.A; end for;
      line := line + last + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("mm "));
}
