//! case: s28_9_5809
//! doc: spec
//! section: 28.9
//! title: an async loop awaiting before capturing a function-typed loop variable and continuing sums to 51200
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5, 30.1
//! expect: run
//! output: 51200
//! notes: Each iteration awaits first. f0 (r=0): k() = n+1, r = n+1. n even: f1 sees
//!   odd r: r = n+2, continue; f2: r = 2n+5; f3: r odd: r = 2n+6. n odd:
//!   f1: r = 2n+3; f2: r odd: r = 2n+4; f3: r = 3n+8. The guard r > 3n+6
//!   never fires. Sum: 2*9900+600 over even n plus 3*10000+800 over odd n =
//!   51200.
module M;
import System;

public class Program
  public static async method Work(n: int): Task<int>
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      await Task.Delay(0);
      if r mod 2 = 1 then
        r := r + 1;
        continue;
      end if;
      if r > 3 * n + 6 then return r; end if;
      var k := lambda() => f() + 1;
      await Task.Delay(0);
      r := r + k();
    end for;
    return r;
  end Work;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + await Work(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
