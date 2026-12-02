//! case: s28_3_9916
//! doc: spec
//! section: 28.3
//! title: self-assignment of an adopted owned Object? local is rejected as a borrow into an owned-state LHS
//! rule: `t := t;` stores the unmarked read `t`, a borrow, into an owned-state
//!   LHS and is rejected at the assignment by this rule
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
  public static method Main(): int
    for var k in 0..<5 do
      var o: Object? := 3;
      o := new Foo(k);
      o := o;
      o := null;
    end for;
    Console.WriteLine(0);
    return 0;
  end Main;
end Program;
