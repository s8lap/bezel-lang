//! case: s28_7_9984
//! doc: spec
//! section: 28.7
//! title: reassigning an Object-typed owned local disposes the displaced object
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.7
//! expect: run
//! output: 400
//! issue: 10035
//! notes: Harvested by R44 h09 from the c27a review probe; verdict traced from the cited sentence.
module Conf;
// trace: Each of 200 iterations: o holds Foo(k); the reassignment disposes it (destructor, D += 1) then stores Foo(k + 1); at scope end the second Foo is disposed (D += 1). 200 x 2 = 400. Printed after the loop.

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
      o := new Foo(k + 1);
    end for;
    Console.WriteLine(Foo.D);
    return 0;
  end Main;
end Program;
