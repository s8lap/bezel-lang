//! case: s28_9_5802
//! doc: spec
//! section: 28.9
//! title: an async body capturing a function-typed loop variable across an await sums to 108067
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 30.1
//! expect: run
//! output: 108067
//! notes: Work(n): f0 (r=0): r mod 3 is 0 and r even, so k() = n+1 after the await,
//!   then r = 2n+1. Later iterations take the r mod 3 = 1 skip, the even
//!   branch or neither. Branch conditions depend on n mod 6; per-n values
//!   are traced by an independent model of the loop rules (selfcheck
//!   record), not by a compiler run. Sum over n in 0..199 = 108067.
module M;
import System;

public class Program
  public static async method Work(n: int): Task<int>
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 3 = 1 then
        r := r + 1;
        continue;
      end if;
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        await Task.Delay(0);
        r := r + k();
      end if;
      r := r + f();
    end for;
    return r;
  end Work;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + await Work(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
