//! case: s39_4_6402
//! doc: spec
//! section: 39.4
//! title: a query over a fresh array of numbers may be bound to a variable
//! rule: The result holds what it took over, disposes it once, after its own cleanup, and
//!   carries the sources that it carries
//! cites: 29.11, 39.4
//! expect: run
//! output: 2
//! issue: 11616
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
