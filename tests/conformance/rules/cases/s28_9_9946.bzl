//! case: s28_9_9946
//! doc: spec
//! section: 28.9
//! title: an inferred generic T bound to a function value, copied into a local and called, 200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.3
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9341 review (r43-rev-m218-9341, probe s16). T is inferred from the
//!   function-valued argument h, and CallOnly copies the function-typed parameter f into the local ff
//!   before calling it. Function-typed locals and parameters carry no disposal obligation, so the copy
//!   is a plain reference to the same function value: the call returns 2 on each of 200 iterations, 400
//!   in all.
module Conf;

public class G
  public static method CallOnly<T>(x: T, f: (T) -> int): int
    var ff := f;
    return ff(x);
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
