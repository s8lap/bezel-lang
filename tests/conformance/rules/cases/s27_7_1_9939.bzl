//! case: s27_7_1_9939
//! doc: spec
//! section: 27.7.1
//! title: a getter through a class pinning one base argument equals the pinned instantiation's getter
//! rule: A lambda never equals a method reference, and property references follow the method-reference rule (the getter is the method).
//! cites: 27.7.1, 27.6, 14.1
//! expect: run
//! stdout: True
//! notes: Harvested from the #9916 review (r43-rev-c305-9916, probe p4_swap, Pin leg). Pin<X> derives from
//!   Pair<X, int>, so Pin<string> inherits the getter of Pair<string, int>. Trace: one comparison,
//!   true. Green on staging (fix #9916).
module Conf;

public class Pair<A, B>
  public property Tag: int => 5;
end Pair;

public class Pin<X>: Pair<X, int>
end Pin;

public class Program
  public static method Main()
    var d: (Pin<string>) -> int := Pin<string>.Tag;
    var e: (Pin<string>) -> int := Pair<string, int>.Tag;
    Console.WriteLine(d = e);
  end Main;
end Program;
