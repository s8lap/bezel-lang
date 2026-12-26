//! case: s39_4_6401
//! doc: spec
//! section: 39.4
//! title: a function value read from a field adds no source to the query it is passed to
//! rule: A function value read from a field, a collection element, a property or indexer, or a
//!   method result contributes nothing
//! cites: 39.4, 39.2
//! expect: run
//! output: 2
module Conf;

import System.Collections.Linq;

public class Rules
  public Large: (int) -> bool := lambda(n: int) => n > 1;
end Rules;
public class Sink
  public static method Take(owned rules: Rules) rules.Dispose(); end Take;
end Sink;

public class Program
  public static method Main()
    var numbers: Array<int> := [1, 2, 3];
    var rules := new Rules();
    using var large := numbers.Where(rules.Large);
    Sink.Take(move rules);
    Console.WriteLine(large.Count());
  end Main;
end Program;
