// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10091 (§22.7, Appendix A.4, v0.361) — a CONSTRUCTOR whose parameter
// list is malformed draws ONE diagnostic, AT the malformed parameter list.
//
// A.4's `ConstructorDecl ::= Visibility "pure"? "constructor" "("
// ParamList? ")" …` has NO name slot, so the `New` written where the
// parameter list belongs is the ONE mistake.
//
// The constructor's recovery now SKIPS the name A.4 has no slot for and
// parses the parameter list that follows it, so the parameter list's own
// diagnostics do not follow the first report, and the constructor's own
// `end` / `;` are not reported as missing because of it.
//
// MEASURED on the base: SIX diagnostics — the parameter list at 3:22, the ':'
// after the parameter name at 3:25, the ')' at 4:3, the constructor's ';'
// at 4:7, and the member loop's "expected member visibility …" at 4:7 and
// at 4:10.
//
// CHECK-NOT: expected ':' after parameter name
// CHECK-NOT: expected ')' to close constructor parameter list
// CHECK-NOT: expected ';' after 'end' of constructor
// CHECK-NOT: expected member visibility
module M;
public class C
  public constructor New()
  // CHECK: :[[@LINE-1]]:22: expected '(' to begin constructor parameter list
  // CHECK-NOT: expected ':' after parameter name
  // CHECK-NOT: expected ')' to close constructor parameter list
  // CHECK-NOT: expected ';' after 'end' of constructor
  // CHECK-NOT: expected member visibility
  end New;
end C;
