// Regression test for issue #10041's fix-forward (§1.4, Appendix A.4 / B.1,
// v0.361) — the reserved-word recovery's resync point must be a token that
// CANNOT occur inside a field's type or initializer.
//
// THE SHAPE is #10041's literal repro. A reserved word stands where a
// member's NAME would (A.4 `FieldDecl ::= Visibility … Identifier ":" Type
// …` admits only an Identifier in the name slot) and the member is missing
// its ':', so #10025's recovery reports ONE diagnostic AT the word and skips
// the rest of the declaration.
//
// THE DEFECT (what this fix-forward repairs). The recovery has to stop at
// the NEXT member's start — otherwise a member without a ';' of its own runs
// the skip straight on into the member that follows it and swallows that
// member's own diagnostic (#10041's F1). But the resync point must be a
// token that cannot occur inside the failed declaration's own type or
// initializer, and several do:
//
//   * `async` and `owned` occur in a type (`owned Foo`, `Array<owned Foo>`)
//     and in an initializer (`async lambda …`, `x as owned Foo`);
//   * an Identifier followed by ':' is what a lambda's parameter
//     (`x: int`), a named argument (`x: 1`), an object initializer's field
//     (`x: 1`) and a `case` pattern's binding (`var x: int`) all look like.
//
// The first fix-forward attempt took ANY of them as a member start, so a
// ';'-terminated declaration that drew ONE diagnostic stopped in the middle
// of its own type or initializer and the cascade came back — 12 diagnostics
// for one cause.
//
// AFTER THE FIX the scan tracks the bracket nesting ('(' / '[' / '{') and the
// nested `end`-terminated constructs ('do' / 'case' / 'try'), and stops only
// at a token that cannot occur inside a field's type or initializer: a
// Visibility keyword, a member-kind keyword, a modifier that modifies a
// member kind (`static method`), or `invariant (` / `polymorphic (`. Each
// shape below draws its own count and no cascade.
//
// ⚠ THE VERDICT IS UNCHANGED: every program is still REJECTED, for the same
// reason (the reserved word). These rows pin the CASCADE, not the verdict.
//
// The sibling lit rows `tests/lit/parser_reserved_member_name_cascade_10041.bzl`
// and `tests/lit/parser_reserved_member_name_nested_end_10041.bzl` pin the
// same property over the compiler's own output, with the exact positions.

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// One shape of the reviewer's table: a program and the number of diagnostic
// lines it must draw.
struct Shape {
    const char* name;
    const char* program;
    std::size_t diagnostics;
};

// The AOT harness reports a compile REJECT as ONE Error diagnostic carrying
// the captured compiler output (aot_support.hpp: "on a compile/link reject …
// one Error diagnostic carrying the driver stderr"). So the COUNT of
// diagnostics is the count of diagnostic LINES in that captured output — the
// compiler prints one line per diagnostic and nothing else.
std::size_t diagnosticLineCount(const std::string& captured) {
    std::size_t lines = 0;
    std::size_t pos = 0;
    while (pos < captured.size()) {
        const std::size_t nl = captured.find('\n', pos);
        const std::string line = captured.substr(
            pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty()) ++lines;
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

// The reserved-word diagnostic itself — the ONE report the failing member
// owes (issue #10025 / #9983).
constexpr std::string_view kReservedWordDiagnostic =
    "`out` is a reserved word and cannot be a field name";

// ── The failed declaration owns its own type and initializer ──────────────
//
// Every shape here is a ';'-terminated declaration whose TAIL holds a token
// that is not a member start: a modifier keyword (`async`, `owned`), an
// Identifier followed by ':' (a lambda's parameter, an object initializer's
// field), or a nested 'end' (a `case` expression, a `do` block in a lambda
// body). MEASURED on the base (r30-c1): ONE diagnostic each. MEASURED on the
// pre-fix-forward tip (f215694e2): 12, 3, 8, 17, 3, 7, 10, 12, 4.
const Shape kTailBelongsToTheFailedMember[] = {
    {"async lambda in an initializer",
     R"BZL(module M;
public class C
  public out := async lambda(x: int): int => x;
  public z: int;
end C;
)BZL", 1},
    {"owned in a function type",
     R"BZL(module M;
public class C
  public out () -> owned Foo;
  public z: int;
end C;
)BZL", 1},
    {"a nested end in a case expression",
     R"BZL(module M;
public class C
  public out := case x when 1 => 2 else 3 end;
  public z: int;
end C;
)BZL", 1},
    {"a nested end in a lambda's do block",
     R"BZL(module M;
public class C
  public out := lambda() => do var q: int := 1; return q; end;
  public z: int;
end C;
)BZL", 1},
    {"owned in an as-expression",
     R"BZL(module M;
public class C
  public out := a as owned Foo;
  public z: int;
end C;
)BZL", 1},
    {"async lambda after a type",
     R"BZL(module M;
public class C
  public out Foo := async lambda() => 1;
  public z: int;
end C;
)BZL", 1},
    {"an object initializer's fields",
     R"BZL(module M;
public class P
  public x: int;
  public y: int;
end P;
public class C
  public out := new P { x: 1, y: 2 };
  public z: int;
end C;
)BZL", 1},
    {"a lambda's parameter in an async initializer",
     R"BZL(module M;
public class C
  public out := async lambda (x: int): int => x;
  public z: int;
end C;
)BZL", 1},
    {"owned in a generic type argument",
     R"BZL(module M;
public class C
  public out Array<owned Foo>;
  public z: int;
end C;
)BZL", 1},
};

// ── An Identifier followed by ':' is NOT a member start ───────────────────
//
// The shape `Identifier ':'` occurs inside a field's type or initializer all
// the time. MEASURED on the pre-fix-forward tip (f215694e2): 3, 6, 5.
const Shape kIdentifierColonIsNotAMemberStart[] = {
    {"an invariant clause without parentheses",
     R"BZL(module M;
public class C
  public x: int;
  public out int
  invariant x > 0;
end C;
)BZL", 1},
    {"an identifier-colon in the type slot",
     R"BZL(module M;
public class C
  public out Foo x: int;
)BZL", 2},
    {"a field with no visibility",
     R"BZL(module M;
public class C
  public out int
  x: int;
end C;
)BZL", 1},
};

// ── The recovery still stops at the NEXT member ──────────────────────────
//
// The other half of #10041's F1: a member without a ';' of its own must NOT
// swallow the member that follows it. MEASURED on the base (r30-c1): 5, 12,
// 3, 4 — the skip-to-';' recovery ran on into the member that followed and
// swallowed it whole, so the member's own diagnostics never appeared.
const Shape kTheNextMemberIsStillReported[] = {
    {"a method after the failed member",
     R"BZL(module M;
public class C
  public out int
  public method M(): int
    return 1;
  end M;
end C;
)BZL", 1},
    {"a constructor after the failed member",
     R"BZL(module M;
public class C
  public out int
  public constructor()
  end constructor;
end C;
)BZL", 1},
    {"a static method after the failed member",
     R"BZL(module M;
public class C
  public out int
  static method Main()
  end Main;
end C;
)BZL", 1},
    {"a record body that ends right after the failed member",
     R"BZL(module M;
public record R
  public out int
end R;
)BZL", 1},
};

// Compile one shape and return the captured compiler output. An empty string
// means the program was NOT rejected (which is itself a failure: every shape
// here is rejected for the reserved word).
std::string capturedDiagnostics(const char* program) {
    auto r = runAot(program);
    if (r.ran) return std::string();
    if (r.diagnostics.diagnostics().empty()) return std::string();
    return r.diagnostics.diagnostics().front().message;
}

}  // namespace

// §1.4 / Appendix A.4, v0.361 — the failed declaration owns its own tail:
// ONE diagnostic per shape, no cascade.
BEZEL_TEST(parser_reserved_member_name_cascade_10041,
           the_failed_declaration_owns_its_own_tail) {
    for (const Shape& shape : kTailBelongsToTheFailedMember) {
        std::cout << "    [ SHAPE ] " << shape.name << "\n";
        const std::string captured = capturedDiagnostics(shape.program);
        BEZEL_EXPECT_FALSE(captured.empty());
        if (captured.empty()) continue;
        BEZEL_EXPECT_EQ(diagnosticLineCount(captured), shape.diagnostics);
        BEZEL_EXPECT_TRUE(captured.find(kReservedWordDiagnostic) !=
                          std::string::npos);
    }
}

// §1.4 / Appendix A.4, v0.361 — an Identifier followed by ':' inside the
// failed declaration's tail is not the next member's start.
BEZEL_TEST(parser_reserved_member_name_cascade_10041,
           an_identifier_colon_in_the_tail_is_not_a_member_start) {
    for (const Shape& shape : kIdentifierColonIsNotAMemberStart) {
        std::cout << "    [ SHAPE ] " << shape.name << "\n";
        const std::string captured = capturedDiagnostics(shape.program);
        BEZEL_EXPECT_FALSE(captured.empty());
        if (captured.empty()) continue;
        BEZEL_EXPECT_EQ(diagnosticLineCount(captured), shape.diagnostics);
        BEZEL_EXPECT_TRUE(captured.find(kReservedWordDiagnostic) !=
                          std::string::npos);
    }
}

// §1.4 / Appendix A.4, v0.361 — the recovery still stops at the next
// member's start, so that member is parsed and its own diagnostic reported.
BEZEL_TEST(parser_reserved_member_name_cascade_10041,
           the_recovery_still_stops_at_the_next_member) {
    for (const Shape& shape : kTheNextMemberIsStillReported) {
        std::cout << "    [ SHAPE ] " << shape.name << "\n";
        const std::string captured = capturedDiagnostics(shape.program);
        BEZEL_EXPECT_FALSE(captured.empty());
        if (captured.empty()) continue;
        BEZEL_EXPECT_EQ(diagnosticLineCount(captured), shape.diagnostics);
        BEZEL_EXPECT_TRUE(captured.find(kReservedWordDiagnostic) !=
                          std::string::npos);
    }
}
