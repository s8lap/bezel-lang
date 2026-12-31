//! case: s41_1_7985
//! doc: spec
//! section: 41.1
//! title: a copy of an element of a fresh owning array may be used in the same expression
//! rule: `Own()[0].ToArray().Count` is admitted
//! cites: 41.1, 37.6
//! expect: run
//! output: 2
//! issue: 11639
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Own(): owned OwningArray<Array<Array<int>>> => [[[1, 2], [3]]];

  public static method Main()
    Console.WriteLine(Own()[0].ToArray().Count);
  end Main;
end Program;
