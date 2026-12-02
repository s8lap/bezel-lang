//! case: s31_2_2_9941
//! doc: spec
//! section: 31.2.2
//! title: a catch arm body may be a nested try statement
//! rule: ends with the statement's `;`. The convenient form for the common one-line arm body that is a statement
//! cites: 31.2.2
//! expect: run
//! stdout: i
//! issue: 10102
//! notes: Harvested from the rev-m71 (#10102) review (probe nested_try)
module Conf;
// trace: the outer Exception arm runs; its body is the nested try statement, ended by its `;`. The inner try throws y and the inner arm catches it and prints i.
public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      Exception => try throw new Exception("y"); catch Exception => Console.WriteLine("i"); end try;
    end;
  end Main;
end Program;
