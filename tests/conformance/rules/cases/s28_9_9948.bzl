//! case: s28_9_9948
//! doc: spec
//! section: 28.9
//! title: a function-valued local passed repeatedly, then reassigned, keeps each version callable, 200x
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry
//!   no disposal obligation
//! cites: 28.9, 22.3
//! expect: run
//! stdout: 60700
//! notes: Harvested from the #9341 review (r43-rev-m218-9341, probe s20). The local h holds a closure
//!   over the loop counter i, is passed to CallOnly twice and called directly, and is then reassigned
//!   to a different closure and passed again. Each pass reads the value h holds at that moment: i + (i
//!   + i) + 5 per iteration, so the total over i from 0 to 199 is 3 * 19900 + 5 * 200 = 60700.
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
        var h: () -> int := lambda() => i;
        acc := acc + G.CallOnly(h, lambda(g: () -> int) => g());
        acc := acc + G.CallOnly(h, lambda(g: () -> int) => g()) + h();
        h := lambda() => 5;
        acc := acc + G.CallOnly(h, lambda(g: () -> int) => g());
      end;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
