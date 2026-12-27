//! case: s39_4_6402
//! doc: spec
//! section: 39.4
//! title: a lazy query over a temporary collection may not be bound to a variable
//! rule: it is treated as a borrow-carrying value whose sources are the call's receiver and the
//!   sources its plain arguments contribute
//! cites: 29.11, 39.4
//! expect: reject
//! diagnostic: temporary
//! issue: 9434
module Conf;
import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Numbers(): owned Array<int> => [1, 2, 3];

  public static method Main()
    using var large := Numbers().Where(lambda(x: int) => x > 1);
    Console.WriteLine(large.Count());
  end Main;
end Program;
