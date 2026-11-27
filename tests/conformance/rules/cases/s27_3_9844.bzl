//! case: s27_3_9844
//! doc: spec
//! section: 27.3
//! title: a lambda body converts a record to Object at a declared local slot
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 5.1, 8.6, 8.5
//! expect: run
//! output: N(Age: 8)
//!   3
//!   s
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, i1_object_slot). The record, int and
//!   string bodies each convert to Object (5.1), the first two by boxing (8.6); the positional-record
//!   default ToString renders `N(Age: 8)` (spec 8.5). The program leaks the 24-byte box; the corpus has
//!   no leak leg, so only the printed lines are pinned.
module Conf;

public record N(Age: int) end N;

public class Program
  public static method Main()
    var n := new N(8);
    var f: () -> Object := lambda() => n;
    var g: () -> Object := lambda() => 3;
    var h: () -> Object := lambda() => "s";
    Console.WriteLine(f().ToString());
    Console.WriteLine(g().ToString());
    Console.WriteLine(h().ToString());
  end Main;
end Program;
