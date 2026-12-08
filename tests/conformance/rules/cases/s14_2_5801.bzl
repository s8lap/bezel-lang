//! case: s14_2_5801
//! doc: spec
//! section: 14.2
//! title: a stdlib class listing IFailure, IOException, satisfies a method bound where T: IFailure
//! rule: that lists I (or any interface extending I) in its inheritance clause, that
//!   inherits from a class which conforms to I
//! cites: 14.2, 31.4
//! expect: run
//! output: 1
//! notes: IOException is IFailure-marked (stdlib 7.5: it derives from Exception and
//!   implements IFailure), so rule 1 holds at the written <IOException>.
//!   System.IO is imported because IOException is not auto-imported (stdlib
//!   7.5).
module Conf;
import System.IO;
public class Helpers
  public static method Tag<T>(): int where T: IFailure
    return 1;
  end Tag;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Tag<IOException>());
    return 0;
  end Main;
end Program;
