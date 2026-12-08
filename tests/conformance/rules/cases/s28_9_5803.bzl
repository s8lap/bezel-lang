//! case: s28_9_5803
//! doc: spec
//! section: 28.9
//! title: a function-typed loop variable stored into a collection and captured by a lambda keeps its value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5
//! expect: run
//! output: 162100
//! notes: Each f is added to ks, then r even: r += f()+1 and continue, else r += f().
//!   Afterwards each stored f is added: 4n+6. n even: r = n+1, 2n+2, 3n+5,
//!   4n+8, total 8n+14; n odd: r = n+1, 2n+3, 3n+5, 4n+9, total 8n+15. Sum:
//!   8*9900+1400 over even n plus 8*10000+1500 over odd n = 162100.
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var ks := new Array<() -> int>();
    var r := 0;
    for var f in fs do
      ks.Add(f);
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        r := r + k();
        continue;
      end if;
      r := r + f();
    end for;
    for var k in ks do r := r + k(); end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
