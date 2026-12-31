//! case: s41_1_7986
//! doc: spec
//! section: 41.1
//! title: an element of a collection in a field of a temporary object may not be bound
//! rule: A collection that is reached from a temporary in another way, through a field, a member or a call that lends it, is checked against that temporary
//! cites: 41.1, 36.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11638
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Holder
  public owned Rows: Array<Array<int>> := [[1, 2], [3]];
end Holder;

public class Program
  public static method Main()
    var q := new Holder().Rows[0];
    Console.WriteLine(q[1]);
  end Main;
end Program;
