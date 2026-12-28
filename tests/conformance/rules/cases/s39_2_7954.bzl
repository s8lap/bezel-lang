//! case: s39_2_7954
//! doc: spec
//! section: 39.2
//! title: a list walk may drop a node by storing over it
//! rule: `cur.Next := move cur.Next!.Next;` transfers nothing, and the store disposes the old
//!   node
//! cites: 39.2, 38.3, 38.4
//! expect: run
//! output: node 2
//!   3
//!   end
//!   node 1
//!   node 3
//! issue: 11619
//! notes: Teardown: `a` runs its own destructor, then the cascade disposes its `Next`.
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
  static method Drop(owned n: Node): int => n.N;

  static method Largest(head: Node)
    var best := head;
    var cur := head;
    while cur.Next <> null do
      if cur.Next!.N < best.N then
        cur.Next := move cur.Next!.Next;
      else
        cur := cur.Next!;
        best := cur;
      end;
    end;
    Console.WriteLine(best.N);
  end Largest;

  public static method Main()
    using var a := new Node(1);
    a.Next := new Node(3);
    a.Next!.Next := new Node(2);
    Largest(a);
    Console.WriteLine("end");
  end Main;
end Program;
