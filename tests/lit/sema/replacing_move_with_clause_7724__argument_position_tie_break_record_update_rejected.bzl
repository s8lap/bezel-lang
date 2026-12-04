// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Issue #7724 / §9.5's tie-break / §28.8.1 *The replacing `move`* /
// Appendix A.7 MoveExpr (v0.350, v0.361): the reject-side twin of
// `replacing_move_with_clause_7724__argument_position_parses`.
//
// After a `move` operand, a `with` followed by `(` and `Identifier :=` is the
// RECORD-UPDATE suffix of the operand - `move r with(X := 1)` is
// `move (r with(X := 1))` - and a `move` of a record-update value is not
// admitted (Appendix A.7's operand rule). The argument position is the same
// position, so the tie-break still reads there: the row beside it opens the
// replacement clause for a `with` that is NOT `(` `Identifier` `:=`, and this
// row keeps the record-update reading.
//
// CHECK: :{{[0-9]+}}:{{[0-9]+}}: `move` of a record-update value is not admitted

module M;

public record Pt(X: int, Y: int);

public class Sink
  public static method Take(p: Pt)
    _ := p;
  end Take;
end Sink;

public class User
  public static method Swap(r: Pt)
    Sink.Take(move r with(X := 1));
  end Swap;
end User;
