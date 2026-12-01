// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10011 (§1.4, A.4, v0.361) — a KEYWORD in the field-name slot that is
// not plausibly the intended name (here `internal`, a second visibility word)
// is NOT reported as "a reserved word and cannot be a field name".
module M;
public class C
  protected internal _value: int;
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: expected field name or member kind keyword
  // CHECK-NOT: is a reserved word
end C;
