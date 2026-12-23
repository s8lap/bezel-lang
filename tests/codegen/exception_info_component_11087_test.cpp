// fix #11087 (§31.4 / §7.2, v0.369): a component read of an `ExceptionInfo`
// reads the record the receiver evaluates to.
//
// THE RULES.
//   §31.4: `public record ExceptionInfo(TypeName: string, Message: string,
//     StackTrace: string);`, an ordinary record.
//   §7.2: a present value of a value type is the payload of its nullable form.
//
// THE DEFECT. The read of the three components knew two receivers: an indexed
// one, taken for an `Array<ExceptionInfo>` whatever it was, and any other, whose
// value was stored in a slot of the record's size. A value of
// `ExceptionInfo?` is larger, and its first word is the presence tag.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

std::string program(const std::string& members, const std::string& body) {
    return R"(
module M;
import System;
import System.Collections.Generic;
public class Program
)" + members + R"(
  public static method Main(): int
)" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

// #11087, the issue's program. Base: stack-buffer-overflow.
BEZEL_TEST(exception_info_component_11087, issue_program_nullable_local_spec_31_4) {
    expectClean(program("", R"(
    var v: ExceptionInfo? := new ExceptionInfo("T5", "M5", "S5");
    if v <> null then Console.WriteLine($"{v.TypeName}-{v.Message}-{v.StackTrace}"); end if;
)"), "T5-M5-S5\n");
}

// The issue's other sources: an assignment, a return, an `out` parameter and a
// field. Base: stack-buffer-overflow.
BEZEL_TEST(exception_info_component_11087, every_nullable_source_spec_7_2) {
    expectClean(program(R"(
  static method Mk(): ExceptionInfo? => new ExceptionInfo("T2", "M2", "S2");
  static method Out(out x: ExceptionInfo?)
    x := new ExceptionInfo("T3", "M3", "S3");
  end Out;
  static method Show(v: ExceptionInfo?)
    if v <> null then
      Console.WriteLine($"{v.TypeName}-{v.Message}-{v.StackTrace}");
    else
      Console.WriteLine("null");
    end if;
  end Show;
)", R"(
    var a: ExceptionInfo? := null;
    Show(a);
    a := new ExceptionInfo("T1", "M1", "S1");
    Show(a);
    var b := Mk();
    if b <> null then Console.WriteLine(b.StackTrace); end if;
    Out(out var c);
    if c <> null then Console.WriteLine(c.Message); end if;
)"), "null\nT1-M1-S1\nS2\nM3\n");
}

// An indexed receiver that is not an `Array`. Base: IR verification fails.
BEZEL_TEST(exception_info_component_11087, dictionary_and_inline_array_elements_spec_31_4) {
    expectClean(program("", R"(
    using var d := new Dictionary<string, ExceptionInfo>();
    d["k"] := new ExceptionInfo("T5", "M5", "S5");
    Console.WriteLine($"{d["k"].TypeName}-{d["k"].StackTrace}");
    var a: [2]ExceptionInfo := [new ExceptionInfo("T6", "M6", "S6"), new ExceptionInfo("T7", "M7", "S7")];
    Console.WriteLine($"{a[0].Message}-{a[1].TypeName}");
)"), "T5-S5\nM6-T7\n");
}

}  // namespace
