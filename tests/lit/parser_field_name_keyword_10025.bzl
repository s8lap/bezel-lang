// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10025 (§1.4, Appendix A.4 / B.1, v0.361) -- a reserved word in the
// field NAME slot not followed by ':' keeps ONE diagnostic AT the word.
module M;
public class C
  public out := 1;
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected ':' after field name
  // CHECK-NOT: expected field name or member kind keyword
end C;
