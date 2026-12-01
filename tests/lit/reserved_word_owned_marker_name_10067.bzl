// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10067 (§1.4, Appendix B.1, §28.3, v0.361) — a USE of the reserved word
// `owned` in the local-declaration initializer position yields ONE
// diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `owned` among the
// unconditionally reserved words.
//
// §28.3 / §28.10: the binding-position TRANSFER MARKER is `var y := owned x;`
// and it names a BINDING — the ownership pass admits only a bare identifier
// as the marker's source (§28.8) — so the `owned` word is the marker exactly
// when an Identifier follows it. A word with no Identifier after it is a USE
// of the name a declaration introduced (#9955's parameter slot, #9983's local
// slot), and the expression path reads that use as an identifier reference.
//
// MEASURED pre-fix (r30-c1): the marker hook site-parses the keyword BEFORE
// parseExpression, so it swallowed the word the declaration introduced, left
// the initializer empty and the parser reported "expected expression" at the
// ';'. This file produced TWO error lines.
//
// Post-fix: ONE error, at the word (line 3, column 19).
module N01;

public class Program
  public method F(owned: int)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `owned` is a reserved word and cannot be a parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected expression
    var a := owned;
  end F;
end Program;
