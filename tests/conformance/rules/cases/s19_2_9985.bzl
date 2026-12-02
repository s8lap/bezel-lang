//! case: s19_2_9985
//! doc: spec
//! section: 19.2
//! title: a valueless return arm body without its terminating semicolon is rejected
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2
//! expect: reject
//! diagnostic: expected ';' after the arm-body statement
//! issue: 9958
//! notes: Harvested by R44 h09 from the m47b review probe; verdict traced from the cited sentence.
module Conf;
// trace: `1 => return,` is a single-statement arm body whose terminating `;` is missing before the separator `,`: the sentence requires the statement's `;` to end the arm body. Twin m47a differs by the `;`.

public class Program
  private static method F(n: int)
    case n of
      1 => return,
      _ => Console.WriteLine("x")
    end;
  end F;
  public static method Main()
    F(1);
  end Main;
end Program;
