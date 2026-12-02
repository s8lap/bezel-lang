//! case: s31_2_2_9943
//! doc: spec
//! section: 31.2.2
//! title: a catch arm body that is an if statement missing then is refused
//! rule: IfStmt          ::= "if" Expression "then" Statement*
//! cites: 31.2.2, 21.2
//! expect: reject
//! diagnostic: then
//! issue: 10102
//! notes: Harvested from the rev-m71 (#10102) review (probe if_malformed)
module Conf;
// trace: the arm body starts an if whose condition `true` is followed by a call, not `then` (A.6 IfStmt). Refused at the missing then.
public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      Exception => if true Console.WriteLine("a"); end if;,
      ArgumentException => Console.WriteLine("b")
    end;
    Console.WriteLine("z");
  end Main;
end Program;
