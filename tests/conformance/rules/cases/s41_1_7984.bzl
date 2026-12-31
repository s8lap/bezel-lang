//! case: s41_1_7984
//! doc: spec
//! section: 41.1
//! title: a copy of an element of a fresh owning array may not be bound
//! rule: `using var a := Own()[0].ToArray();` is rejected
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11639
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Own(): owned OwningArray<Array<Array<int>>> => [[[1, 2], [3]]];

  public static method Main()
    using var a := Own()[0].ToArray();
    Console.WriteLine(a[0][1]);
  end Main;
end Program;
