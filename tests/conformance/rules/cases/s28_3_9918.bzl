//! case: s28_3_9918
//! doc: spec
//! section: 28.3
//! title: an interface local that adopted an owned instance disposes it once when a record displaces it
//! rule: an owned value disposed per drop-on-overwrite
//! cites: 28.7
//! expect: run
//! output: 5
//! issue: 10087
module Conf;

import System;

public interface IShape
  method Area(): int;
end IShape;

public record Sq : IShape
  public S: int;
  public method Area(): int return S * S; end Area;
end Sq;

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
    for var k in 0..<5 do
      var s: IShape? := new Sq(1);
      s := new Sq(2);
      s := new Foo(k);
      s := new Sq(3);
      s := null;
    end for;
    Console.WriteLine(Foo.D);
    return 0;
  end Main;
end Program;
