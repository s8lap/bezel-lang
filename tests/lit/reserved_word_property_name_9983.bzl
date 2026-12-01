// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.4, v0.361) — a reserved word used as a
// PROPERTY NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.4's
// `PropertyDecl ::= Visibility … Identifier ":" Type PropertyBody` admits only
// an Identifier in the name slot.
//
// MEASURED pre-fix (bezelc 0.0.0): the name slot is not an Identifier, so the
// generic "expected property name or '[' for indexer" was reported at the word
// and the word was NOT consumed — the ':' and the type that follow were then
// read as the property's own syntax and the follow-on errors followed.
//
// Post-fix: ONE error, at the word. The accessor block's own `end out;`
// LABEL is the declared name, so it is admitted too (the label slot admits an
// Identifier, and the declared name is now that reserved word).
module M;
public class C
  public property out: int
    get => 0;
  end out;
  // CHECK: :[[@LINE-3]]:{{[0-9]+}}: `out` is a reserved word and cannot be a property name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected property name or '[' for indexer
  // CHECK-NOT: expected ':' after property name
  // CHECK-NOT: expected ';' after 'end' of property accessor block
end C;
