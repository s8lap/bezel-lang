//! case: s14_2_5802
//! doc: spec
//! section: 14.2
//! title: a stdlib class listing IFailure, TimeoutException, satisfies a method bound where T: IFailure
//! rule: that lists I (or any interface extending I) in its inheritance clause, that
//!   inherits from a class which conforms to I
//! cites: 14.2, 31.4
//! expect: run
//! output: 1
//! notes: stdlib 6.1 declares `public class TimeoutException: Exception, IFailure`, so
//!   it lists IFailure (rule 1) and satisfies the bound at the written
//!   <TimeoutException>. System.Threading is imported as the declaring
//!   module.
module Conf;
import System.Threading;
public class Helpers
  public static method Tag<T>(): int where T: IFailure
    return 1;
  end Tag;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Tag<TimeoutException>());
    return 0;
  end Main;
end Program;
