//! case: s29_3_9945
//! doc: spec
//! section: 29.3
//! title: a predeclared out argument in an iterator survives a yield
//! rule: The compiler translates the body into the equivalent state-machine implementation of `IEnumerator<T>`
//! cites: 29.3
//! expect: run
//! output: 10000000000
module Conf;

import System;
import System.Collections.Generic;

public class Program
  public static method Smash(n: int): long
    var a := long(n) + 123456789L;
    var b := a * 3L;
    var c := b + a;
    if n > 0 then return Smash(n - 1) + c; end;
    return c;
  end Smash;
  public static method Step(i: int): IEnumerable<int>
    yield return 0;
    var n: long;
    _ := long.TryParse("10000000000", out n);
    yield return 1;
    Console.WriteLine(n);
  end Step;
  public static method Main(): int
    for var q in Step(5) do _ := Smash(20); end;
    return 0;
  end Main;
end Program;
