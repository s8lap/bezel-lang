// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10147 (§1.4, Appendix A.4 / B.1, v0.361) — a reserved member modifier
// word (`static` here) in the field-name slot is reported ONCE, AT the word.
module M;
public class C
  public static: int;
  // CHECK: :[[@LINE-1]]:10: `static` is a reserved word and cannot be a field name
  // CHECK-NOT: expected field name or member kind keyword
end C;
