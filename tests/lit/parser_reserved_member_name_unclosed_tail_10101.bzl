// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10101 (§1.4, Appendix A.4, v0.361) — the reserved-word recovery's
// resync scan recognises the next member's start only at bracket depth 0 AND
// block depth 0, so a failed member whose tail leaves a bracket group ('(' /
// '[' / '{') or a `do` block UNCLOSED never brings the counters back to 0:
// the scan ran on to EOF, swallowing the members that followed, the class
// body's `end` and the declarations after it.
//
// A Visibility keyword is a RESERVED word and opens a member, and no member
// can be declared inside a field's type or initializer — so it is the next
// member's start at ANY depth. The member that follows the failed one is
// parsed and its own diagnostic is reported, and the class body's `end` is
// no longer eaten (no "expected 'end'" at EOF).
module M;
public class C
  public out := (1 +;
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  public z: int := ;
  // CHECK: :[[@LINE-1]]:20: expected expression
  // CHECK-NOT: expected 'end'
end C;
