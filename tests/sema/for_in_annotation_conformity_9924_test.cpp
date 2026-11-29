// fix #9924 — a `for` loop-variable annotation that is neither the source's
// element type nor implicitly convertible from it was ACCEPTED.
//
// spec §21.4 (v0.360): "An optional type annotation must match or be
// implicitly convertible from the source's element type". `int` has no
// implicit conversion to `string` (§5.1), so `for var x: string in Array<int>`
// is a compile error. The element type is the one sema infers for the
// un-annotated loop (§29.2, §14.1); the annotation is checked against it by
// the §5.1 assignability rule.
//
// The ORACLE for the admitted shapes is the RUN with exact stdout, the AOT
// harness running under LeakSanitizer; the rejected shapes assert the
// specific diagnostic text.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectRuns(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

void expectRejected(const JitResult& r) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "21.4"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "internal:"));
}

const char* kDecls = R"BZL(
module P9924;
import System;
import System.Collections;
public class EnI: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnI;
public class USrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end USrc;
public interface IShape
  method Id(): int;
end IShape;
public class Base: IShape
  public constructor() end constructor;
  public method Id(): int return 1; end Id;
end Base;
public class Derived: Base
  public constructor() base(); end constructor;
end Derived;
)BZL";

JitResult rejectProgram(const std::string& body) {
    return runAot(std::string(kDecls) + "public class Program\n"
        "  public static method Main(): int\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

JitResult runProgram(const std::string& body) {
    return runAotChecked(std::string(kDecls) + "public class Program\n"
        "  public static method Main(): int\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

BEZEL_TEST(for_in_annotation_conformity_9924, array_int_into_string_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var a := new Array<int>();
    a.Add(1);
    var n := 0;
    for var x: string in a do n := n + 1; end for;
)BZL"));
}

BEZEL_TEST(for_in_annotation_conformity_9924, user_ienumerable_int_into_string_rejected) {
    expectRejected(rejectProgram(R"BZL(
    using var u := new USrc();
    var n := 0;
    for var x: string in u do n := n + 1; end for;
)BZL"));
}

BEZEL_TEST(for_in_annotation_conformity_9924, range_int_into_string_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var n := 0;
    for var x: string in 1..3 do n := n + 1; end for;
)BZL"));
}

BEZEL_TEST(for_in_annotation_conformity_9924, long_element_into_int_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var a := new Array<long>();
    a.Add(1);
    var n := 0;
    for var x: int in a do n := n + 1; end for;
)BZL"));
}

BEZEL_TEST(for_in_annotation_conformity_9924, admitted_conversions_run) {
    expectRuns(runProgram(R"BZL(
    var a := new Array<int>();
    a.Add(1); a.Add(2);
    var t := 0;
    for var x: int in a do t := t + x; end for;
    var l: long := 0;
    for var x: long in a do l := l + x; end for;
    var d: double := 0.0;
    for var x: double in a do d := d + x; end for;
    var q := 0;
    for var x: int? in a do q := q + 1; end for;
    var bs := new Array<Derived>();
    using var dv := new Derived();
    bs.Add(dv);
    var ids := 0;
    for var b: Base in bs do ids := ids + b.Id(); end for;
    for var b: IShape in bs do ids := ids + b.Id(); end for;
    var ss := new Array<string>();
    ss.Add("a");
    for var s: string? in ss do Console.WriteLine(s ?? "nil"); end for;
    using var u := new USrc();
    var k := 0;
    for var x: long in u do k := k + 1; end for;
    for var i: long in 1..3 do k := k + 1; end for;
    Console.WriteLine($"{t} {l} {d} {q} {ids} {k}");
)BZL"), "a\n3 3 3 2 2 6\n");
}
