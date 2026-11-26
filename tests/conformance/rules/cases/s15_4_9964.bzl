//! case: s15_4_9964
//! doc: spec
//! section: 15.4
//! title: OwningSet, OwningStack, OwningQueue and OwningLinkedList literals of fresh elements, moved
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.4, 28.8
//! expect: run
//! output: 200 200 200 200
//! issue: 8498
//! notes: Two distinct fresh elements per literal; a Set of distinct class instances keeps both (identity
//!   equality).
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method TOwningSet(owned x: OwningSet<Pt>): int
    using var hold := move x;
    return hold.Count;
  end TOwningSet;

  public static method TOwningStack(owned x: OwningStack<Pt>): int
    using var hold := move x;
    return hold.Count;
  end TOwningStack;

  public static method TOwningQueue(owned x: OwningQueue<Pt>): int
    using var hold := move x;
    return hold.Count;
  end TOwningQueue;

  public static method TOwningLinkedList(owned x: OwningLinkedList<Pt>): int
    using var hold := move x;
    return hold.Count;
  end TOwningLinkedList;

  public static method Main()
    var a := 0;
    var b := 0;
    var c := 0;
    var d := 0;
    for var i in 0 ..< 100 do
      var s: OwningSet<Pt> := [new Pt(1), new Pt(2)];
      a := a + Program.TOwningSet(move s);
      var k: OwningStack<Pt> := [new Pt(1), new Pt(2)];
      b := b + Program.TOwningStack(move k);
      var q: OwningQueue<Pt> := [new Pt(1), new Pt(2)];
      c := c + Program.TOwningQueue(move q);
      var l: OwningLinkedList<Pt> := [new Pt(1), new Pt(2)];
      d := d + Program.TOwningLinkedList(move l);
    end for;
    Console.WriteLine($"{a} {b} {c} {d}");
  end Main;
end Program;
