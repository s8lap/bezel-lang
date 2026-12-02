//! case: s19_2_9982
//! doc: spec
//! section: 19.2
//! title: a nested case statement inside an if statement in an arm body is well-formed with its semicolons
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2
//! expect: run
//! output: 1
//! issue: 10077
//! notes: Harvested by R44 h09 from the m57b review probe; verdict traced from the cited sentence.
module Conf;
// trace: The arm body is the single statement `if .. end if;`, terminated by its `;`. Inside, the nested case arm `_ => return 1;` ends at its own `;`. F(1): n > 0, the inner case selects the wildcard arm, returns 1.

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             case n of
               _ => return 1;
             end;
           end if;
    end;
    return 0;
  end F;
  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
