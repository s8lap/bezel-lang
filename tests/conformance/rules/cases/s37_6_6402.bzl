//! case: s37_6_6402
//! doc: spec
//! section: 37.6
//! title: an iterator frame passed through a generic call is released on each loop test
//! rule: Such a temporary is disposed at the end of the full expression in which it is produced
//! cites: 36.5, 37.6
//! expect: run
//! output: 2
//! issue: 7720
module Conf;
import System.Collections.Generic;

public class Program
  static method Two(): IEnumerable<int>
    yield return 2;
    yield return 4;
  end Two;
  static method Id<T>(x: T): T => x;

  public static method Main()
    var i := 0;
    while Id(Two()).Count() > i do
      i := i + 1;
    end;
    Console.WriteLine(i);
  end Main;
end Program;
