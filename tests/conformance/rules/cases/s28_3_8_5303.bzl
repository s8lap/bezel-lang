//! case: s28_3_8_5303
//! doc: spec
//! section: 28.3.8
//! title: a returned closure that captures nothing from a plain Channel parameter is admitted
//! rule: a method's function-typed return is capture-free under the sink rule
//! cites: 28.3.4
//! expect: run
//! output: 7
//! issue: 10206
//! notes: Admitting twin of the capturing-closure rejection: the lambda captures no
//!   variable, so the function-typed return is capture-free and `f()` prints 7.
module M;
import System;
import System.Threading;
public class C
  public static method Clo(c: Channel<int>): () -> int
    return lambda() => 7;
  end Clo;
  public static method Main(): int
    using var ch := new Channel<int>(1);
    var f := Clo(ch);
    Console.WriteLine(f());
    return 0;
  end Main;
end C;
