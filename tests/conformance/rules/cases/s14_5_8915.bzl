//! case: s14_5_8915
//! doc: spec
//! section: 14.5
//! title: a lambda parameter position Box<R> is closed once an earlier
//!   lambda's return has bound R
//! rule: A later function-typed argument may use bindings an earlier one
//!   produced.
//! cites: 14.5
//! expect: run
//! output: 30
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_generic_arg_position_inorder). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. New in-order twin of
//!   s14_5_8914 (same program with the two lambda parameters swapped).
module Conf;
// trace: x := 3 binds T := int. The first lambda (T closed) returns int and binds R := int; the second lambda's position Box<R> is then Box<int>, closed, so b.val : int. Run builds Box<int>(f(3)) = Box(30) and g returns (30).ToString() = "30".

public class Box<R>
  public val: R;
  public constructor(v: R)
    this.val := v;
  end constructor;
end Box;

public class G
  public static method Run<T, R>(f: (T) -> R, g: (Box<R>) -> string, x: T): string
    var b := new Box<R>(f(x));
    return g(b);
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(v) => v * 10, lambda(b) => b.val.ToString(), 3));
  end Main;
end Program;
