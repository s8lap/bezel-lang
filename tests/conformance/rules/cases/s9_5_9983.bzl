//! case: s9_5_9983
//! doc: spec
//! section: 9.5
//! title: a parenthesised with chain and a with over a fresh built-in record are ordinary record withs
//! rule: `new Point(1, 2) with(Y := 9)` has a record-typed source and is an ordinary record `with` applied to the freshly-constructed value
//! cites: 9.5
//! expect: run
//! output: 2
//!   n7
//!   4
//! notes: Harvested from the #9445 review (r43-rev-m175-9445, probe q2). The parenthesised chain replaces
//!   Value then Key on the copy of a copy; the third line applies `with` to a freshly constructed built-
//!   in record (9.5's own `new Point(1, 2) with(Y := 9)` sentence). Prints 2, n7, 4.
module Conf;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var d := new DictionaryEntry<string, int>("k", 1);
    var e := d with(Value := 2);
    Console.WriteLine(e.Value);
    var f := (d with(Value := 7)) with(Key := "n");
    Console.WriteLine(f.Key + f.Value.ToString());
    var g := new DictionaryEntry<string, int>("a", 1) with(Value := 4);
    Console.WriteLine(g.Value);
    return 0;
  end Main;
end Program;
