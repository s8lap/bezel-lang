//! case: s14_5_8909
//! doc: spec
//! section: 14.5
//! title: a lambda with no parameters has no open position, so it is typed
//!   before a later lambda binds R
//! rule: For each lambda-literal argument in argument order: the bindings
//!   established so far are substituted into its parameter's function type;
//!   if every parameter position of the lambda is then closed, the lambda's
//!   parameters take those types
//! cites: 14.5, 27.3
//! expect: run
//! output: z
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_noparam). Pins #10073's lambda-inference order;
//!   the fix is on r30-c1.
module Conf;
// trace: The first lambda declares no parameter, so every one of its (zero) parameter positions is closed at its turn and its body is typed; its return string equals the closed return slot. The second lambda is typed with T := int (x := 3) and binds R := int. Run returns g() = "z".

public class G
  public static method Run<T, R>(g: () -> string, f: (T) -> R, x: T): string
    return g();
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda() => "z", lambda(v) => v * 10, 3));
  end Main;
end Program;
