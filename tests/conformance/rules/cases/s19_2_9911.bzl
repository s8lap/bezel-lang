//! case: s19_2_9911
//! doc: spec
//! section: 19.2
//! title: a statement-position `case` admits a direct statement as its arm body
//! rule: - **A single statement** (e.g. `=> _x := y;`, `=> return;`, `=> throw new
//!   ArgumentException("nope");`). Valid in statement-position `case` only.
//!   The statement's terminating `;` ends the arm body, and the arm separator
//!   `,` follows.
//! cites: 19.2, A.6, A.7
//! expect: accept
//! issue: 9970
//! notes: Harvested from the #9970 review (rev-n04's B-probes and r44-n04-
//!   parser's s19_2 candidate). The issue's own repro, with the deciding
//!   sentence now quoted from §19.2 rather than paraphrased. The ACCEPTING
//!   twin of the rule is the corpus's s19_2_0003, the same statement wrapped
//!   in a `do … end` block, which A.7 says reads the same way.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The statement-position `case`'s first arm body is the nested
// statement-position `case` written directly. §19.2 admits "A single
// statement" as an arm body in statement position, and A.7's ArmBody reads a
// Statement arm body "as a single statement whose terminating `;` ends the
// arm body". So the direct spelling is admitted.

public choice Ev
  A, B;
end Ev;

public class Program
  public static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
          A => do return 1; end,
          B => do return 2; end
        end case;,
      B => do return 3; end
    end case;
    return 0;
  end F;
end Program;
