//! case: s27_5_9900
//! doc: spec
//! section: 27.5
//! title: writes to a captured Object? local by a closure and by its scope are each read back correctly
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 8.6, 12.7
//! expect: run
//! output: 0
//!   200
//!   0
//! issue: 10751
//! notes: Harvested from the #10751 review (rev-m89, probe a04). A closure that writes a captured
//!   Object? local with a value of a different kind (here the string "t" over an int) must leave every
//!   read-back and every scope-end release correct across 200 calls. Trace: o starts as 1; f() stores
//!   "t" and the read-back sees "t"; o := 2 reads back 2; f() reads "t"; o := 3 reads 3. Every
//!   comparison holds, so Bad stays 0; no Foo is created, so Foo.D is 0. Main prints Foo.D, the call
//!   count 200, and the mismatch counter Bad.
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
    if (o as int) <> 1 then Program.Bad := Program.Bad + 1; end if;
    f();
    if (o as string) <> "t" then Program.Bad := Program.Bad + 1; end if;
    o := 2;
    if (o as int) <> 2 then Program.Bad := Program.Bad + 1; end if;
    f();
    if (o as string) <> "t" then Program.Bad := Program.Bad + 1; end if;
    o := 3;
    if (o as int) <> 3 then Program.Bad := Program.Bad + 1; end if;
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
