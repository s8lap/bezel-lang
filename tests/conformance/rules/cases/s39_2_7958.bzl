//! case: s39_2_7958
//! doc: spec
//! section: 39.2
//! title: a local may be assigned from a call that takes its old value
//! rule: Assigning the local itself, `x := Wrap(move x);`, is no such target and stays legal.
//! cites: 39.2, 38.3
//! expect: run
//! output: 2
//!   node 2
//!   node 1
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
    var w := new Node(2);
    w.Next := n;
    return w;
  end Wrap;

  public static method Main()
    var x := new Node(1);
    x := Wrap(move x);
    Console.WriteLine(x.N);
    x.Dispose();
  end Main;
end Program;
