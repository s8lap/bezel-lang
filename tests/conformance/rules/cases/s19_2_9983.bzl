//! case: s19_2_9983
//! doc: spec
//! section: 19.2
//! title: a try statement with a catch arm as a case arm body is well-formed
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2, 31.2.2
//! expect: run
//! output: 1
//! issue: 10077
//! notes: Harvested by R44 h09 from the m57c review probe; verdict traced from the cited sentence.
module Conf;
// trace: The arm body of `_ =>` is the single statement `try .. end try;`, terminated by its `;`; the catch arm `=> return 2;` ends at its own `;`. The try body returns 1 without throwing, so F(1) = 1.

public class Program
  private static method F(n: int): int
    case n of
      _ => try
             return 1;
           catch ArgumentException
             => return 2;
           end try;
    end;
    return 0;
  end F;
  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
