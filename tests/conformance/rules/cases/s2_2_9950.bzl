//! case: s2_2_9950
//! doc: spec
//! section: 2.2
//! title: a user non-generic Array and the always-available Array<T> are two separate
//!   names
//! rule: a non-generic `Counter` and the always-available `Counter<K>` are two names,
//!   neither colliding with nor shadowing the other
//! cites: 2.2, 2.3, 2.8.3
//! expect: run
//! output: 1
//!   2
module Conf;

public class Array
  public constructor()
  end constructor;
end Array;

public class Program
  public static method Main(): int
    var mine: Array := new Array();
    Console.WriteLine(1);
    var theirs := new Array<int>();
    theirs.Add(10);
    theirs.Add(20);
    Console.WriteLine(theirs.Count);
    return 0;
  end Main;
end Program;
