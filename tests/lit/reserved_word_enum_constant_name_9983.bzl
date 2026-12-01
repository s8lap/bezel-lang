// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.3, v0.361) — a reserved word used as an
// ENUM CONSTANT NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.3's
// `EnumConstant ::= Identifier (":=" ConstExpr)? SerializedClause?` admits
// only an Identifier in the name slot.
//
// MEASURED pre-fix (bezelc 0.0.0): the generic "expected enum constant name
// (enum body requires at least one)" was reported at the word and the word was
// NOT consumed — the ';' that follows was then read as the constant's own
// syntax and the follow-on errors followed. This file produced SEVEN error
// lines.
//
// Post-fix: ONE error, at the word.
module M;
public enum E
  out;
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be an enum constant name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected enum constant name
  // CHECK-NOT: expected ';' after enum constants
end E;
