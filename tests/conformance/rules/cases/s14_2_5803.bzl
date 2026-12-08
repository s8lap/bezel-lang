//! case: s14_2_5803
//! doc: spec
//! section: 14.2
//! title: a stdlib class listing IFailure satisfies a class-level bound where T: IFailure
//! rule: that lists I (or any interface extending I) in its inheritance clause, that
//!   inherits from a class which conforms to I
//! cites: 14.2, 31.4
//! expect: run
//! output: 7
//! notes: The bound is on the class's own parameter and the argument is written,
//!   <IOException>; IOException lists IFailure (stdlib 7.5), so rule 1
//!   holds at the type F1<IOException> reached by its static call.
module Conf;
import System.IO;
public class F1<T> where T: IFailure
  public static method Tag(): int
    return 7;
  end Tag;
end F1;
public class Program
  public static method Main(): int
    Console.WriteLine(F1<IOException>.Tag());
    return 0;
  end Main;
end Program;
