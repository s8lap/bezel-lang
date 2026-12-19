//! case: s27_5_9903
//! doc: spec
//! section: 27.5
//! title: a closure returned after it wrote a captured Object? local still shares that variable with
//!   its scope
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 27.2
//! expect: run
//! output: 0
//!   200
//!   0
//! issue: 10751
//! notes: Harvested from the #10751 review (rev-m89, probe a10). A closure that writes a captured
//!   Object? local with a value of a different kind (here the string "t" over an int) must leave every
//!   read-back and every scope-end release correct across 200 calls. Trace: Make calls f() (stores
//!   "t"), then o := 2, and returns f; the caller invokes it after Make returned, which stores "t" into
//!   the escaped variable. Nothing reads it back and no Foo exists: 0, 200, 0. Main prints Foo.D, the
//!   call count 200, and the mismatch counter Bad.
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
  public static method Make(k: int): () -> ()
    var o: Object? := 1;
    var f := lambda() => do o := "t"; end;
    f();
    o := 2;
    return f;
  end Make;
  public static method Work(k: int): int
    var g := Make(k);
    g();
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
