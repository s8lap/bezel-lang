//! case: s39_2_7959
//! doc: spec
//! section: 39.2
//! title: a field may be assigned from a call that takes its old value
//! rule: while `x.Next := Wrap(move x.Next);` and `x := Wrap(move x);` stay legal
//! cites: 39.2, 38.4
//! expect: run
//! output: 3
//!   2
//!   node 1
//!   node 3
//!   node 2
//! issue: 11617
module Conf;

public class Node
  public N: int;
  public owned Next: Node? := null;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"node {N}");
  end destructor;
end Node;

public class Program
  static method Wrap(owned n: Node): owned Node
    var w := new Node(3);
    w.Next := n;
    return w;
  end Wrap;

  public static method Main()
    using var x := new Node(1);
    x.Next := new Node(2);
    x.Next := Wrap((move x.Next)!);
    Console.WriteLine(x.Next!.N);
    Console.WriteLine(x.Next!.Next!.N);
  end Main;
end Program;
