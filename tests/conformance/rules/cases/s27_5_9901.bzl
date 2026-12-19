//! case: s27_5_9901
//! doc: spec
//! section: 27.5
//! title: a closure called in a loop and a scope store to a captured Object? local are read back
//!   correctly
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 8.6, 12.7
//! expect: run
//! output: 0
//!   200
//!   0
//! issue: 10751
//! notes: Harvested from the #10751 review (rev-m89, probe a12). A closure that writes a captured
//!   Object? local with a value of a different kind (here the string "t" over an int) must leave every
//!   read-back and every scope-end release correct across 200 calls. Trace: each of the 3 iterations
//!   calls f() (o is "t", checked), then stores o := i and reads back i. Bad stays 0; no Foo, so Foo.D
//!   is 0. Main prints Foo.D, the call count 200, and the mismatch counter Bad.
module Conf;

public class Foo
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  destructor
    Foo.D := Foo.D + 1;
  end destructor;
end Foo;
public class Program
  public static Bad: int := 0;
  public static method Work(k: int): int
    var o: Object? := 1;
    var f := lambda() => do o := "t"; end;
    for var i in 0 ..< 3 do
      f();
    if (o as string) <> "t" then Program.Bad := Program.Bad + 1; end if;
      o := i;
    if (o as int) <> i then Program.Bad := Program.Bad + 1; end if;
    end for;
    return 1;
  end Work;
  public static method Main()
    var n := 0;
    for var k in 0 ..< 200 do n := n + Work(k); end for;
    Console.WriteLine(Foo.D);
    Console.WriteLine(n);
    Console.WriteLine(Program.Bad);
  end Main;
end Program;
