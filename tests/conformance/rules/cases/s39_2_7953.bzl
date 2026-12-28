//! case: s39_2_7953
//! doc: spec
//! section: 39.2
//! title: a list walk may not hand on a node while a borrow of another node is live
//! rule: Below, `best` is never the node that is taken out, but that is a relation between two
//!   locals, which paths do not record
//! cites: 39.2
//! expect: reject
//! diagnostic: best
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

  static method Largest(head: Node)
    var best := head;
    var cur := head;
    while cur.Next <> null do
      if cur.Next!.N < best.N then
        var j := (move cur.Next)!;
        cur.Next := move j.Next;
        _ := Drop(move j);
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
