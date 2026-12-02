//! case: s27_3_9854
//! doc: spec
//! section: 27.3
//! title: a lambda argument whose body is an int at an explicitly string-substituted slot is rejected
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 14.5, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10094
//! notes: Harvested by R44 h09 from the m62d review probe; verdict traced from the cited sentence.
module Conf;
// trace: App<string> substitutes V := string, so the slot is () -> string. The body 5 is an int constant; int does not convert to string (5.1: the list has no such row). At a call argument the same check applies after substitution.

public class Program
  public static method App<V>(f: () -> V): V => f();
  public static method Main()
    var s: string := App<string>(lambda() => 5);
  end Main;
end Program;
