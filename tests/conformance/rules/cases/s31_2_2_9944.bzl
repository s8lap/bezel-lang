//! case: s31_2_2_9944
//! doc: spec
//! section: 31.2.2
//! title: a catch arm body statement without its terminating semicolon is refused
//! rule: Every statement terminates with a semicolon.
//! cites: 31.2.2, 1.6
//! expect: reject
//! diagnostic: arm-body statement
//! issue: 10102
//! notes: Harvested from the rev-m71 (#10102) review (probe if_missing_semi)
module Conf;
// trace: the arm body, an if statement, lacks the `;` that ends the statement and the arm body (1.6, 31.2.2); `end;` follows directly. Refused.
public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      Exception => if true then Console.WriteLine("a"); end if
    end;
    Console.WriteLine("z");
  end Main;
end Program;
