//! case: s28_3_9_0115
//! doc: spec
//! section: 28.3.9
//! title: cutting a list at the walked-to node leaves the walking borrow usable
//! rule: Neither changes the sources of `r` itself: the value at `r.f` is not `r` and does not own `r`
//! cites: 28.3.9, 28.3.1
//! expect: run
//! stdout: 2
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
  static method Drop(owned n: Node?)
    n?.Dispose();
  end Drop;

  public static method Main()
    using var l := new Chain();
    l.Push(1);
    l.Push(2);
    l.Push(3);
    var cur: Node := l.Head!;
    while cur.V > 2 do
      cur := cur.Next!;
    end;
    var rest := move cur.Next;
    Drop(move rest);
    Console.WriteLine(cur.V);
  end Main;
end Program;
