//! case: s41_1_7988
//! doc: spec
//! section: 41.1
//! title: the depth of owning collections around a borrowing one does not matter
//! rule: at any depth of owning-family collections
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11639
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Own(): owned OwningArray<OwningArray<Array<Array<int>>>> => [[[[1, 2], [3]]]];

  public static method Main()
    using var a := Own()[0][0].ToArray();
    Console.WriteLine(a[0][1]);
  end Main;
end Program;
