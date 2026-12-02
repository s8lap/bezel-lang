//! case: s19_2_9984
//! doc: spec
//! section: 19.2
//! title: a valueless return statement is an admitted case arm body followed by the arm separator
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2
//! expect: run
//! output: x
//! issue: 9958
//! notes: Harvested by R44 h09 from the m47a review probe; verdict traced from the cited sentence.
module Conf;
// trace: `1 => return;,` is a single-statement arm body (`return;`) with its terminating `;`, then the separator `,`. F(1) returns without printing; F(2) selects the wildcard arm, an expression arm, and prints x. Output: x.

public class Program
  private static method F(n: int)
    case n of
      1 => return;,
      _ => Console.WriteLine("x")
    end;
  end F;
  public static method Main()
    F(1);
    F(2);
  end Main;
end Program;
