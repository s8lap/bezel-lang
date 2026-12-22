//! case: s12_9_9991
//! doc: spec
//! section: 12.9
//! title: an array of arrays converts to a sequence of sequences and iterates
//! rule: Reference-typed T admits the full covariant chain
//! cites: 5.1
//! expect: run
//! output: 10
module Conf;
import System;
import System.Collections;
public class Program
  public static method Sum(e: IEnumerable<int>): int
    var total := 0;
    for var x in e do
      total := total + x;
    end for;
    return total;
  end Sum;
  public static method Flatten(all: IEnumerable<IEnumerable<int>>): int
    var total := 0;
    for var inner in all do
      total := total + Sum(inner);
    end for;
    return total;
  end Flatten;
  public static method Main(): int
    using var outer := new Array<Array<int>>();
    var a: Array<int> := [1, 2];
    var b: Array<int> := [3, 4];
    outer.Add(a);
    outer.Add(b);
    Console.WriteLine(Flatten(outer));
    return 0;
  end Main;
end Program;
