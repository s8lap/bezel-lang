//! case: s19_7_0005
//! doc: spec
//! section: 19.7
//! title: a bare `case` in expression position is not the parenthesized atom
//! rule: The closer is keyed to the position. In expression position the construct
//!   is a parenthesized atom — it opens with `(case` and its closing
//!   parenthesis is the terminator; there is no `end`.
//! cites: 19.7, A.7
//! expect: reject
//! diagnostic: parenthesized atom
//! notes: Harvested from the #9970 review (r44-n04-parser's
//!   s19_7_retired_case_expression_9970). The MUST-STILL-REJECT twin of the
//!   #9970 fix: the fix moves the ARM-BODY position off the expression path;
//!   a bare `case` in EXPRESSION position is still not the expression
//!   construct, and is still rejected.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `var v := case x of … end;` puts an `end`-closed `case` in expression
// position. §19.7 says the expression-position construct is the parenthesized
// atom, whose terminator is the closing parenthesis, so the bare spelling is
// not that construct and is rejected.

public choice Ev
  A, B;
end Ev;

public class Program
  public static method F(x: Ev): int
    var v := case x of
      A => 1,
      B => 2
    end;
    return v;
  end F;
end Program;
