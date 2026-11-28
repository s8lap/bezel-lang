// Codegen -- spec section 28.3 *Unbound owned temporaries* ("A temporary that
// had already transferred -- into an `owned` parameter ... -- is not disposed
// by this pass (its new owner's rules govern)"), section 28.8.1 (an `owned`
// argument transfers ownership to the callee), section 28.1 (the callee owns an
// `owned` parameter and discharges it exactly once) and section 29.11 (the
// vtable-backed wrapper a user `IEnumerable<T>` class is wrapped in at an
// `IEnumerable<T>` formal), v0.360; issue 9850.
//
// A fresh `new` / `move q` / owned-call user `IEnumerable<int>` class passed to
// an `owned IEnumerable<int>` parameter is wrapped in a section 29.11 wrapper
// at the call site, and the wrapper owns the source. The CALLER kept the
// wrapper's scope-end disposal although the `owned` formal took it, so a
// callee that stored the parameter into an owned field (or returned it, or
// adopted it with `using`) saw it freed under it: heap-use-after-free. The
// callee, for its part, never disposed an owned `IEnumerable<T>` parameter.
// With the fix the caller's entry is unwind-only (a later argument that throws
// before the call reclaims it) and the callee discharges the parameter.
//
// Every row goes through runAotChecked (ASan + LSan) and loops 200 times.
// `TSource` yields 1, 2, 3, 4, so `Count()` is 4; `GSrc<T>` yields 1, 2, 3.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

// `members` are extra Program members and must define `Go(i: int): int`; the
// 200-iteration loop adds `Go(i)` to `total`.
std::string program(const std::string& members) {
    return R"BZL(
module Conf;
public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;
public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;
public class GEnum<T>: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end GEnum;
public class GSrc<T>: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new GEnum<T>();
  end GetEnumerator;
end GSrc;
public class Holder
  private owned _s: IEnumerable<int>? := null;
  public constructor() end constructor;
  public method Set(owned v: IEnumerable<int>)
    _s := v;
  end Set;
  public method SetOrThrow(owned v: IEnumerable<int>, k: int)
    if k >= 0 then throw new InvalidOperationException("x"); end;
    _s := v;
  end SetOrThrow;
  public static method SSet(h: Holder, owned v: IEnumerable<int>)
    h.Set(move v);
  end SSet;
  public method N(): int return _s!.Count(); end N;
end Holder;
public class Keeper
  private owned _s: IEnumerable<int>;
  public constructor(owned v: IEnumerable<int>) _s := v; end constructor;
  public method N(): int return _s.Count(); end N;
end Keeper;
public class Program
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;
  public static method Note() end Note;
  public static method Read(owned v: IEnumerable<int>): int
    return v.Count();
  end Read;
)BZL" + members + R"BZL(
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + Go(i);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's repro: a fresh `new` at an `owned` formal of an instance method
// that stores it into an owned field. Red on the base: heap-use-after-free
// (the caller's scope-end entry freed the stored wrapper).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           issue_repro_new_stored_into_owned_field_28_3_transferred_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); h.Set(new TSource()); return h.N();\n"
        "  end Go;\n")), "800\n");
}

// The issue's `move q` spelling (section 28.8.1).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           move_local_stored_into_owned_field_28_8_1_transfer) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); var q := new TSource();\n"
        "    h.Set(move q); return h.N();\n"
        "  end Go;\n")), "800\n");
}

// An owned-call result at the `owned` formal (section 28.3 row 1 producer).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           owned_call_result_stored_into_owned_field_28_3_transferred_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Make(): owned TSource return new TSource(); end Make;\n"
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); h.Set(Make()); return h.N();\n"
        "  end Go;\n")), "800\n");
}

// A generic source class (`GSrc<int>`) at the `owned` formal.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           generic_source_stored_into_owned_field_28_3_transferred_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); h.Set(new GSrc<int>()); return h.N();\n"
        "  end Go;\n")), "600\n");
}

// A STATIC callee that forwards its owned parameter (`move v`) into the
// instance store: the wrapper moves twice and is disposed once, by the field.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           static_callee_forwards_into_store_28_8_1_transfer) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder(); Holder.SSet(h, new TSource()); return h.N();\n"
        "  end Go;\n")), "800\n");
}

// A constructor's `owned` formal stored into a non-nullable owned field.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           constructor_owned_formal_stored_28_3_transferred_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var k := new Keeper(new TSource()); return k.N();\n"
        "  end Go;\n")), "800\n");
}

// The callee returns its owned parameter: ownership moves on to the caller's
// binding, which disposes it at scope end (section 28.1).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           callee_returns_owned_param_28_1_owned_parameter) {
    expectClean(runAotChecked(program(
        "  public static method Pass(owned v: IEnumerable<int>): IEnumerable<int>\n"
        "    return v;\n"
        "  end Pass;\n"
        "  public static method Go(i: int): int\n"
        "    var e := Pass(new TSource()); return e.Count();\n"
        "  end Go;\n")), "800\n");
}

// The callee adopts its owned parameter with `using var u := move v`
// (section 28.10) and disposes it locally.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           callee_adopts_owned_param_with_using_28_10_adoption) {
    expectClean(runAotChecked(program(
        "  public static method UsingV(owned v: IEnumerable<int>): int\n"
        "    using var u := move v;\n"
        "    return u.Count();\n"
        "  end UsingV;\n"
        "  public static method Go(i: int): int\n"
        "    return UsingV(new TSource());\n"
        "  end Go;\n")), "800\n");
}

// The callee discards its owned parameter with `_ := v` (section 28.3): the
// discard disposes the wrapper through its own slot-1 Dispose, not the class
// slot 2 (which on a wrapper is MoveNext).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           callee_discards_owned_param_28_3_discard) {
    expectClean(runAotChecked(program(
        "  public static method Disc(owned v: IEnumerable<int>): int\n"
        "    var n := v.Count();\n"
        "    _ := v;\n"
        "    return n;\n"
        "  end Disc;\n"
        "  public static method Go(i: int): int\n"
        "    return Disc(new TSource());\n"
        "  end Go;\n")), "800\n");
}

// `move q` at an `owned` formal and a LATER argument throws before the call
// runs: the wrapper (which owns q's instance) is reclaimed once on the unwind
// edge and q's own entry no longer frees the instance a second time (section
// 28.3: "a temporary whose transfer point was never reached").
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           move_local_then_later_argument_throws_28_3_unbound_temporary) {
    expectClean(runAotChecked(program(
        "  public static method Read2(owned v: IEnumerable<int>, k: int): int\n"
        "    return v.Count() + k;\n"
        "  end Read2;\n"
        "  public static method Pick(i: int): int\n"
        "    var q := new TSource(); return Read2(move q, Boom(i));\n"
        "  end Pick;\n"
        "  public static method Go(i: int): int\n"
        "    try return Pick(i); catch InvalidOperationException => Note(), end try;\n"
        "    return 1;\n"
        "  end Go;\n")), "200\n");
}

// The callee-side half of the issue: a callee that only READS its `owned
// IEnumerable<int>` parameter must dispose it (section 28.1). Here the caller
// moves an `IEnumerable<int>`-typed local holding a user class, which is not
// wrapped, so before the fix nothing disposed it (LSan: 600 allocations).
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           read_only_callee_disposes_moved_ienumerable_local_28_1_owned_parameter) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var e: IEnumerable<int> := new TSource(); return Read(move e);\n"
        "  end Go;\n")), "800\n");
}

// The same callee-side discharge for an iterator call's result at the `owned`
// formal: the frame is the parameter's value and the callee disposes it.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           read_only_callee_disposes_iterator_result_28_1_owned_parameter) {
    expectClean(runAotChecked(program(
        "  public static method Gen(): IEnumerable<int>\n"
        "    yield return 1; yield return 2;\n"
        "  end Gen;\n"
        "  public static method Go(i: int): int\n"
        "    return Read(Gen());\n"
        "  end Go;\n")), "400\n");
}

// Boundary control (green on the base, named in the commit body): the callee
// throws BEFORE it stores the parameter. By section 28.8.1 the callee owns the
// wrapper from the call's start, so its own unwind edge reclaims it exactly
// once; the caller no longer does. A fix that transferred the wrapper without
// arming the callee's unwind entry would leak it here.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           control_callee_throws_before_store_28_8_1_transfer) {
    expectClean(runAotChecked(program(
        "  public static method Go(i: int): int\n"
        "    var h := new Holder();\n"
        "    try h.SetOrThrow(new TSource(), i); catch InvalidOperationException => Note(), end try;\n"
        "    return 1;\n"
        "  end Go;\n")), "200\n");
}

// Boundary control (green on the base, named in the commit body): an ITERATOR
// callee with an `owned IEnumerable<int>` parameter. The frame captures the
// parameter and its teardown is now the wrapper's one discharge; a fix that
// moved ownership without teaching the frame to dispose it would leak the
// wrapper and the source here.
BEZEL_TEST(owned_ienumerable_param_wrapper_9850,
           control_iterator_callee_owned_param_29_8_frame_teardown) {
    expectClean(runAotChecked(program(
        "  public static method Twice(owned v: IEnumerable<int>): IEnumerable<int>\n"
        "    for var x in v do yield return x * 2; end for;\n"
        "  end Twice;\n"
        "  public static method Go(i: int): int\n"
        "    return Twice(new TSource()).Count();\n"
        "  end Go;\n")), "800\n");
}
