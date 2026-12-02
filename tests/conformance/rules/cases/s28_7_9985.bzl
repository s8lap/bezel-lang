//! case: s28_7_9985
//! doc: spec
//! section: 28.7
//! title: a null store into an Object-typed owned local disposes the held object
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.7
//! expect: run
//! output: 400
//! issue: 10068
//! notes: Harvested by R44 h09 from the c27b review probe; verdict traced from the cited sentence.
module Conf;
// trace: Each iteration: o holds Foo(k); `o := null` disposes it (D += 1) and stores null; `o := new Foo(k)` stores into a null location without disposal; scope end disposes it (D += 1). 200 x 2 = 400.

public interface IShape
  method Area(): int;
end IShape;
public class Foo : IShape
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  public method Area(): int return V; end Area;
  destructor
    Foo.D := Foo.D + 1;
  end destructor;
end Foo;
public class Program
  public static method Main(): int
    for var k in 0..<200 do
      var o: Object? := new Foo(k);
      o := null;
      o := new Foo(k);
    end for;
    Console.WriteLine(Foo.D);
    return 0;
  end Main;
end Program;
