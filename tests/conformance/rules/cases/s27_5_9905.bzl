//! case: s27_5_9905
//! doc: spec
//! section: 27.5
//! title: a closure writing a captured owner's field and the scope writing it are each visible to the
//!   other
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 8.6
//! expect: run
//! output: 0
//!   200
//!   0
//! issue: 10751
//! notes: Harvested from the #10751 review (rev-m89, probe a23). A closure that writes a captured
//!   Object? local with a value of a different kind (here the string "t" over an int) must leave every
//!   read-back and every scope-end release correct across 200 calls. Trace: the lambda captures h and
//!   stores "t" in h.O; the scope stores 2, calls f() again and reads h.O back as "t". Bad stays 0, no
//!   Foo is created. Main prints Foo.D, the call count 200, and the mismatch counter Bad.
module Conf;

public class Foo
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  destructor
    Foo.D := Foo.D + 1;
  end destructor;
end Foo;
public class Holder
  public O: Object? := 1;
end Holder;
public class Program
  public static Bad: int := 0;
  public static method Work(k: int): int
    using var h := new Holder();
    var f := lambda() => do h.O := "t"; end;
    f();
    h.O := 2;
    f();
    if (h.O as string) <> "t" then Program.Bad := Program.Bad + 1; end if;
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
