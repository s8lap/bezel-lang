//! case: s19_7_0006
//! doc: spec
//! section: 19.7
//! title: a bare `case` in expression position is not the parenthesized atom, with a do-block arm body
//! rule: The closer is keyed to the position. In expression position the construct
//!   is a parenthesized atom — it opens with `(case` and its closing
//!   parenthesis is the terminator; there is no `end`.
//! cites: 19.7, A.7
//! expect: reject
//! diagnostic: parenthesized atom
//! notes: Harvested from the #9970 review (r44-n04-parser's
//!   s19_7_retired_case_do_arm_recovery_9970). The shape whose extent the
//!   recovery must consume whole: a bare `case` in expression position whose
//!   arm body is a `do … end` block. The arm-body shape does not make the
//!   retired spelling admissible.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `var v := case x of … end;` puts an `end`-closed `case` in expression
// position, with a `do … end` arm body. §19.7 says the expression-position
// construct is the parenthesized atom, whose terminator is the closing
// parenthesis, so the bare spelling is not that construct and is rejected —
// and the arm body's shape changes nothing about that.

public choice Ev
  A, B;
end Ev;

public class Program
  public static method F(x: Ev): int
    var v := case x of
      A => do return 1; end,
      B => 3
    end;
    return v;
  end F;
end Program;
