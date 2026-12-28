//! case: s39_2_7956
//! doc: spec
//! section: 39.2
//! title: an object may not be stored in a field of its own through a call that takes it
//! rule: It counts for every consume on the right side, so `x.Next := Wrap(move x);` is
//!   rejected as well
//! cites: 39.2, 38.1
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
module Conf;

public class Node
  public owned Next: Node? := null;
end Node;

public class Program
  static method Wrap(owned n: Node): owned Node
    var w := new Node();
    w.Next := n;
    return w;
  end Wrap;

  public static method Main()
    var x := new Node();
    x.Next := Wrap(move x);
    Console.WriteLine("end");
  end Main;
end Program;
