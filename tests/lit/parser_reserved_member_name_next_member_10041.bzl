// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10041 (§1.4, Appendix A.4 / B.1, v0.361) — #10025's skip-to-';'
// recovery after a reserved word in a member-name slot swallowed the NEXT
// member's own diagnostic. The failing member has no ';' of its own, so the
// skip ran on into the member that followed it and consumed it whole.
//
// ONE diagnostic at the reserved word, and the next member's own diagnostic
// is still reported.
module M;
public class C
  public out int
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  public x: ;
  // CHECK: :[[@LINE-1]]:13: expected type name
end C;
