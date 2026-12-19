//! case: s27_5_9904
//! doc: spec
//! section: 27.5
//! title: a closure and a method both writing a captured class field are each visible to the other
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 8.6
//! expect: run
//! output: 0
//!   200
//!   0
//! issue: 10751
//! notes: Harvested from the #10751 review (rev-m89, probe a22). A closure that writes a captured
//!   Object? local with a value of a different kind (here the string "t" over an int) must leave every
//!   read-back and every scope-end release correct across 200 calls. Trace: the lambda captures this,
//!   so O is the instance field. f() stores "t"; O := 2; f() stores "t"; O := 3 reads back 3 as int.
//!   Bad stays 0, no Foo is created. Main prints Foo.D, the call count 200, and the mismatch counter
//!   Bad.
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
  public method Run(k: int): int
    var f := lambda() => do O := "t"; end;
    f();
    O := 2;
    f();
    O := 3;
    if (O as int) <> 3 then Program.Bad := Program.Bad + 1; end if;
    return 1;
  end Run;
end Holder;
public class Program
  public static Bad: int := 0;
  public static method Work(k: int): int
    using var h := new Holder();
    _ := h.Run(k);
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
