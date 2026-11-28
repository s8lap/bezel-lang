//! case: s27_5_9732
//! doc: spec
//! section: 27.5
//! title: a closure formed inside a lambda body outlives its maker and reads the shared written string cell
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 140
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe
//!   r04_env_of_env_inner_outlives_outer).
module Conf;

public class Program
  public static method Make(n: int): () -> int
    var s := "a" + n.ToString();
    var mk: () -> (() -> int) := lambda() => lambda() => s.Length;
    s := "bb" + n.ToString();
    var g := mk();
    s := "ccc" + n.ToString();
    return g;
  end Make;

  public static method Make2(n: int): () -> (() -> int)
    var s := "a" + n.ToString();
    var mk: () -> (() -> int) := lambda() => lambda() => s.Length;
    s := "bb" + n.ToString();
    return mk;
  end Make2;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 10 do
      var g := Make(i);
      total += g();
      total += g();
      var mk := Make2(i);
      var g2 := mk();
      mk := lambda() => lambda() => 0;
      total += g2();
      total += g2();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
