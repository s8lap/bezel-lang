//! case: s7_7_9786
//! doc: spec
//! section: 7.7
//! title: a lambda body may return a ?? join whose left is a closure-returning call
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 806
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c26_lambda_body_nonnull). The
//!   lambda k returns GetNull() ?? Mk(); GetNull is null so each call yields a fresh Mk (x + 3).
//!   200 * Mk(1) = 800, plus F(1) + NF!(1) = 6, total 806. Leak-only on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;
  public NF: ((int) -> int)? := lambda(x: int) => x * 4;
  public NN: ((int) -> int)? := null;

  public method GetN(): ((int) -> int)? => this.NF;

  public method GetNull(): ((int) -> int)? => this.NN;
end Holder;

public class Program

  public static method Mk(): (int) -> int => lambda(x: int) => x + 3;

  public static method Main()
    using var h := new Holder();
    var t := 0;
    for var i in 0 ..< 200 do
      var k: () -> (int) -> int := lambda(): (int) -> int => h.GetNull() ?? Program.Mk();
      var r := k();
      t := t + r(1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
