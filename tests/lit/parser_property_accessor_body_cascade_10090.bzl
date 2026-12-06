// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10090 (§23.3, Appendix A.4, v0.361) — a PROPERTY whose accessor body
// is malformed draws ONE diagnostic, AT the malformed body.
//
// A.4's `AccessorBody ::= "=>" (Expression | AssignmentStmt | "do"
// Statement* "end") ";" | ";"` — the body of the accessor below is neither
// `=> expr` nor `;`, so it is malformed.
//
// The accessor's recovery now RESYNCHRONISES at its own ';' (A.4's
// AccessorBody is ';'-terminated), so the property's own `end`/`;` are not
// reported as missing and the class's own `end C;` is left for the class.
//
// MEASURED on the base: FIVE diagnostics — the accessor body at 3:30, the
// property's missing 'end' at 3:30, the property's missing ';' at 3:30, and
// the member loop's "expected member visibility …" at 3:30 and at 3:31.
//
// CHECK-NOT: expected 'end' to close property accessor block
// CHECK-NOT: expected ';' after 'end' of property accessor block
// CHECK-NOT: expected member visibility
module M;
public class C
  public property P: int get 1;
  // CHECK: :[[@LINE-1]]:30: expected '=>' or ';' in accessor body
  // CHECK-NOT: expected 'end' to close property accessor block
  // CHECK-NOT: expected ';' after 'end' of property accessor block
  // CHECK-NOT: expected member visibility
end C;
