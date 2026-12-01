// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.6, v0.361) — a reserved word used as a
// LOCAL CONST NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.6's
// `LocalConstDecl ::= "const" Identifier (":" Type)? ":=" ConstExpr ";"`
// admits only an Identifier in the name slot.
//
// MEASURED pre-fix (bezelc 0.0.0): the generic "expected name in local const
// declaration" was reported at the word and the word was NOT consumed — the
// type, the initializer and the ';' that follow were then read as the
// declaration's own syntax and the follow-on errors followed. This file
// produced TEN error lines.
//
// Post-fix: ONE error, at the word.
module M;
public class C
  public method F(): int
    const out: int := 0;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a local const name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected name in local const declaration
    // CHECK-NOT: expected expression
    return 0;
  end F;
end C;
