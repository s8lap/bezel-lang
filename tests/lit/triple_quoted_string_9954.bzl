// fix #9954 — an unsupported `"""` string literal must draw ONE diagnostic
// that names the construct, at the opening quote.
//
// §18.4 / §18.6 / §18.5 (v0.361): Bezel's string forms are `"…"` (§18.4),
// `@"…"` (§18.6), `$"…"` (§18.5) and `$@"…"` (§18.7) — there is NO
// triple-quoted form, and §1.2's token taxonomy is closed (a token is a
// keyword, identifier, literal, operator or punctuation symbol — there is no
// "unknown literal" token).
//
// BEFORE the fix the lexer read `"""` as `""` + `"` — an empty string literal
// and the start of another — so the text the writer meant as ONE literal was
// lexed as ordinary tokens and the parser reported one `expected ';'` per
// token of it: FOUR diagnostic lines for this program, and 17 for the
// ergonomics study's JSON text (row N011 of
// docs/research/ergonomics-study/r43/data/recheck-frictions.tsv) — none of
// them naming the literal.
//
// AFTER the fix this program produces exactly ONE diagnostic, at the opening
// `"""`, naming the construct and pointing at the forms the spec does define.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | wc -l | FileCheck %s --check-prefix=COUNT

module Probe.Triple;

public class Program
  public static method Main()
    const text := """{"a":1}""";
    Console.WriteLine(text);
  end Main;
end Program;

// The cascade is gone: no `expected ';'` line at all, before or after the one
// diagnostic that is left. (A negative directive scans only the region between
// the surrounding matches, so the needle is written on BOTH sides.)
// CHECK-NOT: expected ';'
// CHECK: :[[@LINE-9]]:{{[0-9]+}}: triple-quoted string literal is not a Bezel string form
// CHECK-SAME: §18.4
// CHECK-NOT: expected ';'

// The output is EXACTLY one line: the diagnostic above, and nothing else.
// COUNT: {{^1$}}
