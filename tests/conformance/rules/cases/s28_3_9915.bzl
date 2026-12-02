//! case: s28_3_9915
//! doc: spec
//! section: 28.3
//! title: a live alias of an adopted owned Object? local freezes the displacing store
//! rule: disposes the displaced value per drop-on-overwrite
//! cites: 28.7
//! expect: reject
//! diagnostic: still live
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
    var n := 0;
    for var k in 0..<5 do
      var o: Object? := 3;
      o := new Foo(k);
      var q := o;
      o := null;
      if q is Foo then n := n + 1; end if;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
