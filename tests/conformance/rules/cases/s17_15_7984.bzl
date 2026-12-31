//! case: s17_15_7984
//! doc: spec
//! section: 17.15
//! title: a query over an owned binding may be used up in the body of the atom
//! rule: One that is produced after an earlier clause has bound an owned production is excepted
//! cites: 17.15, 37.6, 39.4
//! expect: run
//! output: 2
//! issue: 11634
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Make(): owned Array<int> => [1, 2];

  static method Each(xs: Array<int>): IEnumerable<int>
    for var x in xs do
      yield return x;
    end;
  end Each;

  public static method Main()
    Console.WriteLine((var b := Make(); Each(b).Count()));
  end Main;
end Program;
