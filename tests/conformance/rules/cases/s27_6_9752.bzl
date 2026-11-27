//! case: s27_6_9752
//! doc: spec
//! section: 27.6
//! title: a by-copy record receiver reference outlives the receiver that formed it
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.5
//! expect: run
//! stdout: 1000
module Conf;

public record Rs(A: int, S: string)
  public method M(i: int): int => i + A + S.Length;
end Rs;

public class Program
  static method G(i: int): int => i + 100;

  static method Mk(): ((int) -> int)
    var rs: Rs? := new Rs(7, "s7");
    var f := rs?.M ?? G;
    rs := null;
    return f;
  end Mk;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 100 do
      var g := Mk();
      tot := tot + g(1);
    end for;
    Console.WriteLine(tot);
  end Main;
end Program;
