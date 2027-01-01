//! case: s39_2_7984
//! doc: spec
//! section: 39.2
//! title: a value of type `T` read before a transfer is a copy at `int`
//! rule: At each instantiation the body must satisfy what these rules ask of it with the type argument written in place of `T`
//! cites: 39.2, 3.6
//! expect: run
//! output: 6
//!   4
//! issue: 11645
module Conf;

import System.Collections.Generic;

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
    using var s := new Stack2<int>();
    s.Push(4);
    s.Push(6);
    Console.WriteLine(s.Pop());
    Console.WriteLine(s.Pop());
  end Main;
end Program;
