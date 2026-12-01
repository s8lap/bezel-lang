// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.2-A.4, v0.361) — a reserved word used as a
// TYPE NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and every type declaration's name slot
// admits only an Identifier.
//
// MEASURED pre-fix (bezelc 0.0.0): the generic "expected type name" was
// reported at the word and the word was NOT consumed — the body that follows
// was then read as the type's own syntax and the follow-on errors followed.
// This file produced FIVE error lines.
//
// Post-fix: ONE error, at the word.
module M;
public class out
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a type name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected type name
  // CHECK-NOT: expected '{' to open type body
end out;
