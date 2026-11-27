//! case: s28_9_9945
//! doc: spec
//! section: 28.9
//! title: a function value passed as a generic T argument and called through a function-typed
//!   parameter, 200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.3
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9341 review (r43-rev-m218-9341, probe s17). The local h is a function
//!   value passed as the T argument of CallOnly, which calls f(x) with f a function-typed parameter
//!   whose argument is itself a function value. A function-typed parameter carries no disposal
//!   obligation, so the call is a plain borrowed use and h stays valid: each call returns 2, 400 over
//!   200 iterations.
module Conf;

public class G
  public static method CallOnly<T>(x: T, f: (T) -> int): int
    return f(x);
  end CallOnly;

end G;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      do
        var h: () -> int := lambda() => 2;
        acc := acc + G.CallOnly<() -> int>(h, lambda(g: () -> int) => g());
      end;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
