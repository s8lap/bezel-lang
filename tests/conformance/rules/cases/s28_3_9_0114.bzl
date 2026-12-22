//! case: s28_3_9_0114
//! doc: spec
//! section: 28.3.9
//! title: pushing onto the front of a linked list stores the moved head under a live borrow of it
//! rule: Two rows are excepted, a `move` into a local (K3.4) and a store into an owned field (K3.1): the value stays in the body's view, and the borrow follows it
//! cites: 28.3.9, 28.3.1
//! expect: run
//! stdout: 2
//!   1
//!   2
//! issue: 7434
module Conf;

public sealed class Q
  public N: int := 1;
end Q;

public sealed class R
  public owned f: Q? := new Q();
  public property F: Q => f!;
  public method Take(): owned Q? => move f;
end R;

public sealed class Node
  public V: int;
  public owned Next: Node? := null;
  public Prev: Node? := null;
  public constructor(v: int)
    V := v;
  end constructor;
end Node;

public sealed class Chain
  public owned Head: Node? := null;
  public method Push(v: int)
    var node := new Node(v);
    var old := Head;
    node.Next := move Head;
    Head := node;
    if old <> null then
      old.Prev := Head!;
    end;
  end Push;
end Chain;

public class Program
  public static method Main()
    using var l := new Chain();
    l.Push(1);
    l.Push(2);
    Console.WriteLine(l.Head!.V);
    Console.WriteLine(l.Head!.Next!.V);
    Console.WriteLine(l.Head!.Next!.Prev!.V);
  end Main;
end Program;
