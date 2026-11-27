//! case: s27_6_9751
//! doc: spec
//! section: 27.6
//! title: an interface-typed receiver of ?. is captured by reference over 250 iterations; null falls back
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.5
//! expect: run
//! stdout: 56625
module Conf;

public interface IH
  method M(i: int): int;
end IH;

public class Hx: IH
  private A: int;

  public constructor(a: int)
    this.A := a;
  end constructor;

  public method M(i: int): int => i + A;
end Hx;

public class Program
  static method G(i: int): int => i + 100;

  public static method Main()
    var tot := 0;
    for var k in 0 ..< 250 do
      using var h := new Hx(k);
      var hn: IH? := h;
      var f := hn?.M ?? G;
      tot := tot + f(1);
      var hm: IH? := null;
      var g := hm?.M ?? G;
      tot := tot + g(1);
    end for;
    Console.WriteLine(tot);
  end Main;
end Program;
