// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10067 (§1.4, Appendix B.1, §28.3, v0.361) — a USE of the reserved word
// `owned` in the ASSIGNMENT-RHS position yields ONE diagnostic, AT the word,
// and no cascade.
//
// §28.3 / §28.7 / §28.10: the assignment-position TRANSFER MARKER is
// `y := owned x;` and it names a BINDING (§28.8), so the `owned` word is the
// marker exactly when an Identifier follows it. A word with no Identifier
// after it is a USE of the name a declaration introduced (#9955), which the
// expression path reads as an identifier reference.
//
// MEASURED pre-fix (r30-c1): the marker hook site-parses the keyword BEFORE
// parseExpression, so it swallowed the word the declaration introduced, left
// the right-hand side empty and the parser reported "expected expression" at
// the ';'. This file produced TWO error lines.
//
// Post-fix: ONE error, at the word (line 3, column 19).
module N02;

public class Program
  public method F(owned: int)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `owned` is a reserved word and cannot be a parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected expression
    var a := 1;
    a := owned;
  end F;
end Program;
