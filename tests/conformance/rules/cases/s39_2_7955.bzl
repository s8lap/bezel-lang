//! case: s39_2_7955
//! doc: spec
//! section: 39.2
//! title: a list walk may hand on a node through a method of its own
//! rule: take it out in a method of its own, `DropNext(cur);`, where no other borrow is live
//! cites: 39.2, 38.4
//! expect: run
//! output: node 2
//!   3
//!   end
//!   node 1
//!   node 3
//! issue: 11619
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

  static method DropNext(prev: Node)
    var j := (move prev.Next)!;
    prev.Next := move j.Next;
    _ := Drop(move j);
  end DropNext;

  static method Largest(head: Node)
    var best := head;
    var cur := head;
    while cur.Next <> null do
      if cur.Next!.N < best.N then
        DropNext(cur);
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
