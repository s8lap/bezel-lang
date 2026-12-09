//! case: s14_5_8905
//! doc: spec
//! section: 14.5
//! title: a constructor's lambdas are typed against the class's explicit
//!   type arguments, in written order
//! rule: Inference covers **method-level** type parameters only.
//! cites: 14.5, 22.7
//! expect: run
//! output: 31
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_ctor_inorder). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1.
module Conf;
// trace: Class-level type arguments are written (Pair<int, int>) and never inferred, so both lambdas' positions are the closed int. s := g(f(3)): f(3) = 30, g(30) = (30 + 1).ToString() = "31".

public class Pair<T, R>
  public s: string;
  public constructor(f: (T) -> R, g: (R) -> string, x: T)
    this.s := g(f(x));
  end constructor;
end Pair;

public class Program
  public static method Main()
    var p := new Pair<int, int>(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3);
    Console.WriteLine(p.s);
  end Main;
end Program;
