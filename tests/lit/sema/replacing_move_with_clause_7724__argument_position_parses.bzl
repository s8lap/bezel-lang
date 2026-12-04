// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Issue #7724 / §28.8.1 *The replacing `move`* / Appendix A.7
// `MoveExpr ::= "move" PrimaryExpr ("with" Expression)?` (v0.350, v0.361):
// the replacing `move`'s `with` clause at an ARGUMENT position.
//
// The issue reported `f(move x.F with e)` in argument position as a PARSE
// error - "expected ':=' in `with` init-assignment" - because the `with` after
// the move operand fell into §9.5's record-update suffix, whose recovery path
// demands `Identifier :=`. The parser leg was fixed by 18c0262c0 (narrow
// #7567): the move operand is parsed with the postfix `with` restricted to
// §9.5's tie-break, and any other `with` opens the replacement clause.
//
// No row pinned the ARGUMENT position - the two existing rows
// (`replacing_move_with_clause_7567__field_parses_then_declined` and
// `replacing_move_with_clause_7567__local_binding_rejected`) pin a `return`
// position and a local-binding position - so this row does.
//
// The clause PARSES here; the exchange is not lowered yet (issue #5923), so
// sema declines it precisely. The rejection must come from the sema
// diagnostic, never from a syntax error: the pre-fix diagnostics (the retired
// pre-v0.208 record-update spelling, "expected ':=' in `with`
// init-assignment", "expected identifier in `with` init-assignment" and the
// "expected ';' after expression statement" cascade) must all be absent.
//
// CHECK-NOT: retired pre-v0.208
// CHECK-NOT: expected ':=' in `with` init-assignment
// CHECK-NOT: expected identifier in `with` init-assignment
// CHECK-NOT: expected ';' after expression statement
// CHECK: :{{[0-9]+}}:{{[0-9]+}}: the replacing `move` (`move loc with e`, §28.8.1

module M;

public class Res
  public constructor()
  end constructor;
end Res;

public class Holder
  public owned F: Res := new Res();
  public constructor()
  end constructor;
end Holder;

public class Sink
  public static method Take(owned r: Res)
    _ := r;
  end Take;
end Sink;

public class User
  public static method Swap(h: Holder)
    Sink.Take(move h.F with new Res());
  end Swap;
end User;
