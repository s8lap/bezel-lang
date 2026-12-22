//! case: s29_7_9957
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator drops an owned local that the body would dispose later
//! rule: the implicit scope-end drop of an undischarged plain-`var` owned local
//! cites: 29.7, 28.3
//! expect: run
//! output: 1\ndtor\nend
//! issue: 11081
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Cell
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor
    Console.WriteLine("dtor");
  end destructor;
end Cell;
public class Program
  static method Gen(): IEnumerable<int>
    var m := new Cell(1);
    yield return m.V;
    m.Dispose();
    yield return 3;
  end Gen;
  public static method Main(): int
    for var v in Program.Gen() do
      Console.WriteLine(v);
      break;
    end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
