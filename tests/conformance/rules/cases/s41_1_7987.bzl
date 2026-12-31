//! case: s41_1_7987
//! doc: spec
//! section: 41.1
//! title: a copy of a collection in a field of a temporary object may not be bound
//! rule: and so is a copy of its elements
//! cites: 41.1, 36.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11639
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Holder
  public owned Rows: Array<Array<int>> := [[1, 2], [3]];
end Holder;

public class Program
  public static method Main()
    using var a := new Holder().Rows.ToArray();
    Console.WriteLine(a[0][1]);
  end Main;
end Program;
