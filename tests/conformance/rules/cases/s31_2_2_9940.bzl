//! case: s31_2_2_9940
//! doc: spec
//! section: 31.2.2
//! title: a catch arm body may be a compound if statement, followed by a second arm
//! rule: ends with the statement's `;`. The convenient form for the common one-line arm body that is a statement
//! cites: 31.2.2, 19.2
//! expect: run
//! stdout: a
//! issue: 10102
//! notes: Harvested from the rev-m71 (#10102) review (probe if_two_arms)
module Conf;
// trace: the thrown ArgumentException matches the first arm. Its body is the statement `if true then ..`  whose `;` ends the arm body (31.2.2); `,` separates the arms. The if is taken, so it prints a. The second arm is never run.
public class Program
  public static method Main()
    try
      throw new ArgumentException("x");
    catch
      ArgumentException => if true then Console.WriteLine("a"); end if;,
      Exception => while false do end while;
    end;
  end Main;
end Program;
