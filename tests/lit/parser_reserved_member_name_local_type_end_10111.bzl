// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10111 (§1.4, Appendix A.4, Appendix A.6, §21.10, v0.361) — the
// reserved-word recovery's resync scan counts the nested `end`-terminated
// constructs of the failed member's tail with ONE counter, so a LOCAL TYPE
// DECLARATION's `end` closed the block that held it: the block's own `end`
// was left at depth 0, where the scan read it as the BODY's `end` — so the
// class body's `end C;` was eaten and the cascade ran on to the end of the
// file.
//
// A.6 `LocalTypeDecl ::= RecordDecl | EnumDecl` (§21.10) is a STATEMENT, so
// it can occur inside the failed declaration's tail, and it carries an `end`
// of its OWN (`end R;`). The `end`-terminated constructs are kept on a
// STACK, so an `end` closes the INNERMOST open one and the scan's resync
// point is the tail's own `end`.
module M;
public class C
  public out := lambda() => do
    record R
      public x: int;
    end R;
  end;
  // CHECK: :[[@LINE-5]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  public z: int;
end C;
// CHECK-NOT: expected top-level declaration
