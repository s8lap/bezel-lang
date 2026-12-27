//! case: s39_4_7954
//! doc: spec
//! section: 39.4
//! title: a chain of queries over a named array may be looped over and bound
//! rule: the one query that is bound holds the first one and has the source `xs`
//! cites: 39.4, 29.11
//! expect: run
//! output: 20
//!   30
//!   300
//! issue: 11616
module Conf;

public class Program
  public static method Main()
    using var xs: Array<int> := [1, 2, 3];
    for var y in xs.Where(lambda(i) => i > 1).Select(lambda(i) => i * 10) do
      Console.WriteLine(y);
    end for;
    using var q := xs.Where(lambda(i) => i > 2).Select(lambda(i) => i * 100);
    for var y in q do
      Console.WriteLine(y);
    end for;
  end Main;
end Program;
