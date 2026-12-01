//! case: s19_2_0003
//! doc: spec
//! section: 19.2
//! title: statement arms and do-block arms nest inside a statement-position case
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2, A.6
//! expect: run
//! stdout: 2 3 10 20 30
//! notes: Harvested from the #9953 review (rev-m01-9953, probe c_stmt_case_nested_do_and_stmt_arms_run).
//!   Trace. F(A, B): x = A selects the do-block arm, whose nested statement-position case selects
//!   `B => do return 2; end`, so 2. F(B, A): `B => do return 3; end`, so 3. G(1): `1 => r := 10;` then
//!   the case ends and `return r` gives 10. G(2): `2 => return 20;` returns 20 from G (19.2: `return`
//!   exits the enclosing callable). G(5): `_ => r := 30;` gives 30. Line: `2 3 10 20 30`.
module Conf;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => do
        case y of
          A => do return 1; end,
          B => do return 2; end
        end case;
      end,
      B => do return 3; end
    end case;
    return 0;
  end F;

  private static method G(n: int): int
    var r := 0;
    case n of
      1 => r := 10;,
      2 => return 20;,
      _ => r := 30;
    end case;
    return r;
  end G;

  public static method Main()
    Console.WriteLine($"{F(Ev.A, Ev.B)} {F(Ev.B, Ev.A)} {G(1)} {G(2)} {G(5)}");
  end Main;
end Program;
