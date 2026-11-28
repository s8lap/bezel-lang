// Regression tests for issue #9840 -- a stdlib §5 terminal (`Count`, ...) over
// a BARE-IDENTIFIER field whose static type is `IEnumerable<T>` (implicit
// `this`, or a static field) disposed the field as if it were a temporary.
//
// WHAT THE DOCUMENTS REQUIRE (spec §28.3 announcement table, §28.9, v0.360;
// stdlib §5, v0.360): a field is owned by its object and disposed once, at the
// object's release; a terminal over it only lends. A temporary (`new`, a call
// result) is the terminal's to dispose.
//
// THE DEFECT: `materializeVtableIEnumerableToArray` classified an identifier
// as named only for a local or parameter, so `_s.Count()` freed the field's
// source: a heap-use-after-free at the holder's release (and, since #9563, on
// the throw edge). Every row below is RED on the base and GREEN after.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::runAotChecked;

namespace {

std::string source(const std::string& elem, int throwAt, int curThrowAt,
                   const std::string& extraFields = "",
                   const std::string& ctorBody = "",
                   const std::string& curExpr = "_i") {
    std::string s = "module Conf;\n"
                    "public class TEnum: IEnumerator<" + elem + ">\n"
                    "  private _i: int := 0;\n" + extraFields +
                    "  public constructor()\n" + ctorBody + "  end constructor;\n"
                    "  public method MoveNext(): bool\n";
    if (throwAt >= 0)
        s += "    if _i = " + std::to_string(throwAt) +
             " then throw new InvalidOperationException(\"boom\"); end;\n";
    s += "    _i := _i + 1;\n"
         "    return _i <= 4;\n"
         "  end MoveNext;\n";
    if (curThrowAt >= 0)
        s += "  public property Current: " + elem + "\n"
             "    get => do\n"
             "      if _i = " + std::to_string(curThrowAt) +
             " then throw new InvalidOperationException(\"boom\"); end;\n"
             "      return " + curExpr + ";\n"
             "    end;\n"
             "  end Current;\n";
    else
        s += "  public property Current: " + elem + " => " + curExpr + ";\n";
    s += "end TEnum;\n"
         "public class TSource: IEnumerable<" + elem + ">\n"
         "  public constructor() end constructor;\n"
         "  public method GetEnumerator(): owned IEnumerator<" + elem + ">\n"
         "    return new TEnum();\n"
         "  end GetEnumerator;\n"
         "end TSource;\n";
    return s;
}


// `field` is the holder's field declaration, `use` the terminal expression.
std::string prog(int throwAt, const std::string& field, const std::string& use,
                 const std::string& extraMembers = "") {
    return source("int", throwAt, -1) +
           "public class Holder\n"
           "  " + field + "\n" + extraMembers +
           "  public constructor() end constructor;\n"
           "  public method Run(): int\n"
           "    return " + use + ";\n"
           "  end Run;\n"
           "end Holder;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    var h := new Holder();\n"
           "    var caught := 0;\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n"
           "      try\n"
           "        total := total + h.Run();\n"
           "      catch\n"
           "        var e: InvalidOperationException => caught := caught + 1;\n"
           "      end;\n"
           "    end for;\n"
           "    Console.WriteLine(caught);\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* kInst = "private owned _s: IEnumerable<int> := new TSource();";
// A static field source is not covered: it crashes independently of this
// fix (issue #9842).

}  // namespace

BEZEL_TEST(materialize_field_source_9840, implicit_this_field_no_throw) {
    expectClean(prog(-1, kInst, "_s.Count()", ""), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, implicit_this_field_throw_mid_drain) {
    expectClean(prog(2, kInst, "_s.Count()", ""), "200\n0\n");
}

BEZEL_TEST(materialize_field_source_9840, explicit_this_field_no_throw) {
    expectClean(prog(-1, kInst, "this._s.Count()", ""), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, explicit_this_field_throw_mid_drain) {
    expectClean(prog(2, kInst, "this._s.Count()", ""), "200\n0\n");
}

BEZEL_TEST(materialize_field_source_9840, property_getter_over_field_no_throw) {
    expectClean(prog(-1, kInst, "S.Count()", "  public property S: IEnumerable<int> => _s;\n"), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, property_getter_over_field_throw_mid_drain) {
    expectClean(prog(2, kInst, "S.Count()", "  public property S: IEnumerable<int> => _s;\n"), "200\n0\n");
}


// fix #9845 (spec §28.3 announcement table, §28.9, v0.360): a postfix `!` on a
// nullable field only asserts non-null, so `_s!.Count()` must be classified as
// reading the NAMED field, exactly like `_s.Count()`. Every row below is RED on
// the base (the field is freed as a temporary) and GREEN after the fix.
namespace {
const char* kNullInst = "private owned _s: IEnumerable<int>? := new TSource();";
// A temporary behind `!` is still the terminal's to dispose; these controls pin
// that the unwrap does not stop the fresh-temporary arm.
const char* kMake = "  public method Make(): owned IEnumerable<int>?\n"
                    "    return new TSource();\n"
                    "  end Make;\n";
}  // namespace

BEZEL_TEST(materialize_field_source_9840, nullable_bang_implicit_this_field_no_throw_9845) {
    expectClean(prog(-1, kNullInst, "_s!.Count()", ""), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, nullable_bang_implicit_this_field_throw_mid_drain_9845) {
    expectClean(prog(2, kNullInst, "_s!.Count()", ""), "200\n0\n");
}

BEZEL_TEST(materialize_field_source_9840, nullable_bang_explicit_this_field_no_throw_9845) {
    expectClean(prog(-1, kNullInst, "this._s!.Count()", ""), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, nullable_bang_explicit_this_field_throw_mid_drain_9845) {
    expectClean(prog(2, kNullInst, "this._s!.Count()", ""), "200\n0\n");
}

// Control (base-green by design): a fresh temporary behind `!` is disposed by
// the terminal, so the owned source must be freed exactly once (no leak under
// the checked oracle).
BEZEL_TEST(materialize_field_source_9840, nullable_bang_call_temporary_no_throw_9845) {
    expectClean(prog(-1, "", "Make()!.Count()", kMake), "0\n800\n");
}

BEZEL_TEST(materialize_field_source_9840, nullable_bang_call_temporary_throw_mid_drain_9845) {
    expectClean(prog(2, "", "Make()!.Count()", kMake), "200\n0\n");
}
