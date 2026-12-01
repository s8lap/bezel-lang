// fix #10018 — a `for` loop variable annotated `Object` over a source whose
// ELEMENT type is nullable was ACCEPTED: §5.1 *Reference conversions*
// (v0.361) says "A nullable `T?` is none of these kinds: by the lifting rule
// above it converts at most to `Object?`, never to `Object` (§7.1), so an
// un-narrowed `Animal?` is rejected at an `Object` parameter as it is at an
// `Animal` one", so the annotation `Object` is not "implicitly convertible
// from the source's element type" (§21.4) — and the `null` element then
// reached a variable typed non-nullable `Object`.
//
// Before the fix the program compiled and printed `1` and `null`. The
// diagnostic is the §7 nullability one the local-declaration path gives for
// the same conversion ("the initializer for `x` is nullable but the target
// type is non-nullable (§7)"), reported at the `for` statement — the position
// the sibling §21.4 element/annotation diagnostics use.
//
// The ORACLE is the REJECT: the compiler must refuse the program, with that
// exact diagnostic text at that exact line and column.

#include <cstdint>
#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

const char* kProgram = R"BZL(
module P10018;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var ni := new Array<int?>(); ni.Add(1); ni.Add(null);
    for var x: Object in ni do Console.WriteLine(x); end for;
    return 0;
  end Main;
end Program;
)BZL";

// The 1-based line and column of `needle` inside `src`.
void positionOf(const std::string& src, std::string_view needle,
                std::uint32_t& line, std::uint32_t& column) {
    const std::size_t at = src.find(needle);
    line = 1;
    column = 1;
    for (std::size_t i = 0; i < at; ++i) {
        if (src[i] == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    }
}

// True iff the compiler REFUSED the program with EXACTLY this diagnostic,
// reported at this line and column. The AOT harness packs a genuine compile
// reject as ONE Error diagnostic carrying the driver's stderr, whose lines
// read `<path>:<line>:<col>: <message>`.
bool rejectsWith(const std::string& src, std::uint32_t line,
                 std::uint32_t column, const std::string& message) {
    JitResult r = runAot(src);
    if (r.ran) return false;
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(column) + ": " + message + "\n";
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            (d.message + "\n").find(want) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// The issue's own repro: `for var x: Object in Array<int?>`.
BEZEL_TEST(for_in_object_annotation_nullable_element_10018,
           object_annotation_over_nullable_element_rejected) {
    const std::string src = kProgram;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    positionOf(src, "for var x: Object", line, column);
    BEZEL_EXPECT_TRUE(rejectsWith(
        src, line, column,
        "the element of the `for` source (\xC2\xA7""21.4: an annotation must "
        "match or be implicitly convertible from the source's element type) "
        "is nullable but the target type is non-nullable (\xC2\xA7""7)"));
}
