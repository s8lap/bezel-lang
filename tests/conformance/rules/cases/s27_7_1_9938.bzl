//! case: s27_7_1_9938
//! doc: spec
//! section: 27.7.1
//! title: a getter through a class whose base arguments are swapped equals the swapped instantiation's getter
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! stdout: True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p4_swap, Rev leg; the unequal
//!   cross-instantiation comparison is left out as unpinned, see s27_7_1_9203). Rev<X, Y> derives from
//!   Pair<Y, X>, so Rev<int, string> inherits the getter of Pair<string, int> and Rev<int, string>.Tag
//!   equals Pair<string, int>.Tag. Trace: one comparison, true. Green on staging (fix #9916).
module Conf;

public class Pair<A, B>
  public property Tag: int => 5;
end Pair;

public class Rev<X, Y>: Pair<Y, X>
end Rev;

public class Program
  public static method Main()
    var a: (Rev<int, string>) -> int := Rev<int, string>.Tag;
    var c: (Rev<int, string>) -> int := Pair<string, int>.Tag;
    Console.WriteLine(a = c);
  end Main;
end Program;
