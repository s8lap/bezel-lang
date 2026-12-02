//! case: s31_2_2_9942
//! doc: spec
//! section: 31.2.2
//! title: a break statement inside a catch arm's if body leaves the enclosing for loop
//! rule: ends with the statement's `;`. The convenient form for the common one-line arm body that is a statement
//! cites: 31.2.2, 21.5
//! expect: run
//! output: 0
//!   1
//! issue: 10102
//! notes: Harvested from the rev-m71 (#10102) review (probe loop_break; the range 0..3 is assumed to bound i by 2 at the break, per the original probe)
module Conf;
// trace: each iteration throws and the arm runs an if statement that breaks when i = 2. At i = 0 and 1 the if is not taken, the catch completes and i is printed. At i = 2 break leaves the loop before printing. Output 0 then 1 (the range 0..3 reaches 2 before any later value).
public class Program
  public static method Main()
    for var i in 0..3 do
      try
        throw new Exception("x");
      catch
        Exception => if i = 2 then break; end if;
      end;
      Console.WriteLine($"{i}");
    end for;
  end Main;
end Program;
