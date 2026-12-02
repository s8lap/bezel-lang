//! case: s19_2_9981
//! doc: spec
//! section: 19.2
//! title: a single-statement arm body that is an if statement needs its terminating semicolon
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2
//! expect: reject
//! diagnostic: expected ';' after the arm-body statement
//! issue: 10077
//! notes: Harvested by R44 h09 from the m57a review probe; verdict traced from the cited sentence.
module Conf;
// trace: The arm body of `_ =>` is the single statement `if .. end if` with no terminating `;` after `end if`; the sentence says the statement's terminating `;` ends the arm body, so the missing `;` is the one error. Twin m57b adds the `;`.

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             return 1;
           end if
    end;
    return 0;
  end F;
  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
