//! case: s28_9_9947
//! doc: spec
//! section: 28.9
//! title: a function value captured by an inner closure and also called directly in a generic method,
//!   200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.3
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9341 review (r43-rev-m218-9341, probe s15). CallOnly captures its
//!   parameters x and f in a closure l and returns l() + f(x). The function value h passed as x is used
//!   through the closure and through the direct call, both borrowed uses of a function-typed parameter
//!   with no disposal obligation, so each call returns 2 + 2 = 4: 800 over 200 iterations.
module Conf;

public class G
  public static method CallOnly<T>(x: T, f: (T) -> int): int
    var l := lambda() => f(x);
    return l() + f(x);
  end CallOnly;

end G;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      do
        var h: () -> int := lambda() => 2;
        acc := acc + G.CallOnly(h, lambda(g: () -> int) => g());
      end;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
