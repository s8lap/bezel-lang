// Regression pin for issue #7588 — a catch arm's `do … end` BLOCK was left
// with `span.end == 0`.
//
// THE DEFECT. `src/parser/Parser_Stmts.cpp`'s catch-arm ArmBody dispatch
// builds the arm's `do … end` block INLINE (`ast::DoEndBlock`), because the
// arm-body form of `do … end` has no trailing `;` and so cannot go through
// `parseStatement()` (whose `DoEndBlock` production requires one). The inline
// block stamped `blk->span.begin = doLoc` — and never `blk->span.end`, which
// therefore stayed the default `SourceLocation{}` (line 0, column 0, offset 0).
// The plain `do … end` STATEMENT has no such gap: it is built by
// `parseStatementImpl()` and `stampSpan` in `parseStatement()` gives it both
// ends.
//
// WHY THE SPAN END MATTERS. The block's end IS the block's SCOPE END, and two
// ownership consumers read it as such:
//
//   * §28.14 (`src/ownership/Ownership_Checks.cpp`, the `scopedBlockEndStack_`
//     push) — the freeze interval's upper bound for a `using var` declared
//     inside the block. With `span.end == 0` that bound is 0, and the
//     freeze's test is `loc.offset >= fr.scopeEndLoc.offset`, which EVERY
//     offset satisfies — so the §28.14 freeze is silently OFF for every
//     `using var` in a catch arm's `do … end` block, while the same shape in
//     a plain `do … end` statement is frozen.
//
//   * #7406 (§28.10, the pin scope end) — the range over which a
//     borrow-initialized `using var` pins its source, and the catch arm's
//     dominance block. With `span.end == 0` the pin's range collapses to the
//     last statement's end and the dominance block is the empty range
//     `{begin, 0}`.
//
// THE FIX is in the parser: the inline catch-arm block stamps
// `blk->span.end = current_.location` after the `end` (and after the
// optional `;`), which is the same convention the plain `do … end`
// statement's `stampSpan` uses — the offset just past the block's
// terminator.
//
// The rows below pin the SPAN itself (the parser's own product); the
// ownership-side consequence of the same span is pinned by
// `tests/ownership/catch_arm_do_block_scope_end_7588_test.cpp`.
//
// Spec citations (v0.361):
//   §A.6  — `DoEndBlock ::= "do" Statement* "end" ";"`.
//   §A.7  — `ArmBody ::= Expression | Statement | "do" Statement* "end"` — the
//           third form is the catch arm's inline `do … end` block.
//   §28.14 / §28.10 — the consumers that read the block's end.

#include "support/parse_support.hpp"
#include "test_harness.hpp"

#include "ast/Node.hpp"

using bezel::test::parseAll;

namespace {

// The catch arm's `do … end` block, out of a parsed program whose single
// method body is a `try` with one catch arm. Returns null when the shape is
// not what the row expects.
const bezel::ast::DoEndBlock* catchArmDoBlock(const bezel::test::ParseResult& r) {
    if (!r.sourceFile || r.sourceFile->topDecls.empty()) return nullptr;
    const auto* td = dynamic_cast<const bezel::ast::TypeDecl*>(
        r.sourceFile->topDecls.back().get());
    if (!td || td->members.empty()) return nullptr;
    const auto* md =
        dynamic_cast<const bezel::ast::MethodDecl*>(td->members[0].get());
    if (!md || md->stmts.empty()) return nullptr;
    const auto* trys =
        dynamic_cast<const bezel::ast::TryStmt*>(md->stmts[0].get());
    if (!trys || trys->catches.empty()) return nullptr;
    return dynamic_cast<const bezel::ast::DoEndBlock*>(
        trys->catches[0].body.get());
}

}  // namespace

// #7588-1: the catch arm's `do … end` block, WITHOUT the optional `;` (the
// arm-body form of A.7's third ArmBody alternative). Pre-fix the block's
// `span.end` is the default `SourceLocation{}` — line 0, column 0, offset 0 —
// so the §28.14 and §28.10 consumers read a zero scope end.
BEZEL_TEST(parser_catch_arm_do_block_span_7588,
           catch_arm_do_block_span_end_is_stamped) {
    auto r = parseAll(
        "module M;\n"
        "public class Main\n"
        "  public static method F(): int\n"
        "    try\n"
        "      return 1;\n"
        "    catch ArgumentException\n"
        "      => do\n"
        "           return 2;\n"
        "         end\n"
        "    end try;\n"
        "    return 0;\n"
        "  end F;\n"
        "end Main;\n");
    const auto* blk = catchArmDoBlock(r);
    BEZEL_EXPECT_TRUE(blk != nullptr);
    if (!blk) return;
    // The `do` keyword's position was already stamped pre-fix.
    BEZEL_EXPECT_TRUE(blk->span.begin.line > 0);
    BEZEL_EXPECT_TRUE(blk->span.begin.column > 0);
    // The block's END was NOT: pre-fix these are all zero.
    BEZEL_EXPECT_TRUE(blk->span.end.line > 0);
    BEZEL_EXPECT_TRUE(blk->span.end.column > 0);
    BEZEL_EXPECT_TRUE(blk->span.end.offset > blk->span.begin.offset);
}

// #7588-2: the SAME block WITH the optional `;` (the statement-form spelling
// the parser also accepts in arm-body position). The end is the offset just
// past the `;`, matching the plain `do … end` statement's convention. Pre-fix
// this spelling was equally unstamped.
BEZEL_TEST(parser_catch_arm_do_block_span_7588,
           catch_arm_do_block_with_semicolon_span_end_is_stamped) {
    auto r = parseAll(
        "module M;\n"
        "public class Main\n"
        "  public static method F(): int\n"
        "    try\n"
        "      return 1;\n"
        "    catch ArgumentException\n"
        "      => do\n"
        "           return 2;\n"
        "         end;\n"
        "    end try;\n"
        "    return 0;\n"
        "  end F;\n"
        "end Main;\n");
    const auto* blk = catchArmDoBlock(r);
    BEZEL_EXPECT_TRUE(blk != nullptr);
    if (!blk) return;
    BEZEL_EXPECT_TRUE(blk->span.begin.line > 0);
    BEZEL_EXPECT_TRUE(blk->span.end.line > 0);
    BEZEL_EXPECT_TRUE(blk->span.end.offset > blk->span.begin.offset);
}
