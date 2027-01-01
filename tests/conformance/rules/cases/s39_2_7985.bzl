//! case: s39_2_7985
//! doc: spec
//! section: 39.2
//! title: a value of type `T` read before a transfer is a live borrow at a class
//! rule: At each instantiation the body must satisfy what these rules ask of it with the type argument written in place of `T`
//! cites: 39.2, 3.6
//! expect: reject
//! diagnostic: live
//! issue: 11645
module Conf;

import System.Collections.Generic;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Node<T>
  private _v: T;
  public owned Next: Node<T>? := null;

  public constructor(v: T)
    _v := v;
  end constructor;

  public property V: T => _v;
end Node;

public class Stack2<T>
  private owned _top: Node<T>? := null;
  private owned _pool: OwningArray<Node<T>> := new OwningArray<Node<T>>();

  public method Push(v: T)
    var n := new Node<T>(v);
    n.Next := move _top;
    _top := n;
  end Push;

  public method Pop(): T
    var v := _top!.V;
    var n := (move _top)!;
    _top := move n.Next;
    _pool.Add(move n);
    return v;
  end Pop;
end Stack2;

public class Program
  public static method Main()
    using var a := new Item(4);
    using var s := new Stack2<Item>();
    s.Push(a);
    Console.WriteLine(s.Pop().N);
  end Main;
end Program;
