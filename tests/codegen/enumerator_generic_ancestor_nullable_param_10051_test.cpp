// Regression tests for issue #10051 -- a `Current` on a GENERIC ANCESTOR
// reached through a GENERIC MIDDLE CLASS whose parameter is WRAPPED in a
// NULLABLE type argument (`Mid<U>: AbsG<U?>`, `Leaf: Mid<long>`) LOST the
// nullable carrier, and `x ?? 0L` CRASHED the compiler (bezelc SIGSEGV).
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 (v0.361): the base clause
// is an INSTANTIATION of the ancestor, so `Mid<long>` instantiates
// `AbsG<long?>` and the ancestor's `T` is `long?` -- a NULLABLE VALUE type
// whose representation is the tagged `{i8 hasValue; i64 value}` struct (§7.1).
// Spec §7.7: `x ?? d` reads the left operand's `hasValue` tag and yields the
// left operand's value when the tag is set. Spec §29.2 / stdlib §5: the
// enumerator's `Current` is what the consumer reads.
//
// THE DEFECT. The shared ancestor-substitution walk
// (`Emitter::computeAncestorGenericSubst`, src/codegen/LlvmBackend_Calls2.cpp)
// replaced a base-clause argument that is a BARE PARAMETER REFERENCE of the
// level with the level's binding RAW (`arg = it->second`). A NULLABLE one
// (`U?` -- a bare Named type-parameter ref carrying `nullable = true`) is
// exactly that shape, so the `?` was DROPPED: `AbsG`'s `T` was bound to the
// bare `long` instead of `long?`.
//
// MEASURED on the base arm (r30-c1 @ 1ed27d46c, `BEZEL_DUMP_IR=1`):
//
//     base   %"class.Leaf$spec0" = type { ptr, i8, i64, i32 }        <- bare i64
//            %68 = call i1 @"bz$Conf.AbsG$MoveNext"(ptr %51)          <- the ERASED template
//            %91 = call i32 @"bz$Conf.AbsG$Current"(ptr %57)          <- the ERASED template
//     control %"class.Leaf$spec0" = type { ptr, i8, { i8, i64 }, i32 } <- the carrier
//            %118 = call { i8, i64 } @"AbsG$Current$spec"(ptr %57)     <- the SPECIALIZATION
//
// so the ancestor was instantiated at `AbsG<long>`: the class's closed binding
// did not match the element type, the class was neither an arm nor a root of
// the checked enumerator set, and the loop variable's element type fell back
// to the ERASED placeholder. `x ?? 0L` then reached `nullablePrimHasValue`
// with a non-aggregate -- `CreateExtractValue` returned null and `setName`
// dereferenced it -- so bezelc died with SIGSEGV (exit 139) and produced NO
// diagnostic at all.
//
// THE FIX: the walk substitutes the level's binding THROUGH the argument
// (`TypeInstantiator::substitute`), which preserves the `T?` nullability
// exactly as it preserves the composition of a CONSTRUCTED wrapper (#10042's
// arm).
//
// Every row is RED on the base (r30-c1 @ 1ed27d46c): the compiler CRASHES
// (exit 139) on rows 1 and 3, and on row 2.
//
// ROWS
//   Row 1 -- the ISSUE'S OWN REPRO (the METHOD spelling), 200x, plain AOT.
//   Row 2 -- the PROPERTY spelling of the same declaration, 200x.
//   Row 3 -- the ISSUE'S OWN REPRO under the ASan/LSan net
//            (`runAotChecked`), 200x: the enumerators allocate, so the row
//            also pins that the driven `Current` leaks nothing.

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

// The issue's own repro with the 200-round loop the leak check needs: every
// round must read the element at the class's closed ancestor bindings
// (`AbsG`'s `T := long?`), so every round's sum is 10000000000 (the element
// 5000000000, yielded twice).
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

// The ISSUE'S OWN REPRO (the METHOD spelling), verbatim from #10051, with the
// 200-round loop: `x ?? 0L` reads the nullable carrier's tag, so the
// compiler must not crash and the element must be read at the carrier.
BEZEL_TEST(enumerator_generic_ancestor_nullable_param_10051,
           non_virtual_t_typed_current_on_nullable_generic_ancestor_200x) {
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
  public method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<U?>
  public constructor(t: U?) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(5000000000L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + (x ?? 0L); end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000000 "));
}

// The PROPERTY spelling of the same declaration (#9997's spelling): the
// nullable carrier is lost the same way, and `x ?? 0L` crashes the same way.
BEZEL_TEST(enumerator_generic_ancestor_nullable_param_10051,
           non_virtual_t_typed_current_property_on_nullable_generic_ancestor_200x) {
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
public abstract class Mid<U>: AbsG<U?>
  public constructor(t: U?) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(5000000000L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + (x ?? 0L); end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000000 "));
}

// The ISSUE'S OWN REPRO under the ASan/LSan net: the enumerators allocate
// once per round, so the row also pins that the driven `Current` leaks
// nothing (a leak check that `runAot` cannot make -- see tests/README.md).
BEZEL_TEST(enumerator_generic_ancestor_nullable_param_10051,
           nullable_generic_ancestor_current_asan_200x) {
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
  public method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<U?>
  public constructor(t: U?) base(t); end constructor;
end Mid;
public class Leaf: Mid<long>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(5000000000L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + (x ?? 0L); end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000000 "));
}
