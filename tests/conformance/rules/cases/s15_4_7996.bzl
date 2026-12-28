//! case: s15_4_7996
//! doc: spec
//! section: 15.4
//! title: AddRange from a call that returns an array of strings is admitted
//! rule: What a bulk copy takes from any other fresh borrowing-family temporary is sourced
//!   where its elements came from, and the store rule judges those sources.
//! cites: 15.4, 41.1
//! expect: run
//! output: b
//! issue: 11624
module Conf;

public class Program
  static method Names(): owned Array<string> => ["a", "b"];

  public static method Main()
    using var all := new Array<string>();
    all.AddRange(Names());
    Console.WriteLine(all[1]);
  end Main;
end Program;
