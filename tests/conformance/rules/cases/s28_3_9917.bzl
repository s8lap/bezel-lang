//! case: s28_3_9917
//! doc: spec
//! section: 28.3
//! title: a borrowed parameter may not be stored into an Object? local that adopted owned state
//! rule: Assigning a borrow to an owned-state LHS, or an owned value to a
//!   borrowed-state LHS, is rejected
//! cites: 28.7
//! expect: reject
//! diagnostic: borrow
//! issue: 10087
module Conf;

import System;

public class Foo
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor
    Console.WriteLine("d");
  end destructor;
end Foo;

public class Program
  public static method Make(k: int): owned Foo
    return new Foo(k);
  end Make;

  public static method Work(b: Foo, k: int): int
    var o: Object? := 3;
    o := Make(k);
    o := b;
    o := null;
    return k;
  end Work;

  public static method Main(): int
    using var b := new Foo(1);
    Console.WriteLine(Work(b, 1));
    return 0;
  end Main;
end Program;
