//! case: s29_3_9959
//! doc: spec
//! section: 29.3
//! title: choice pattern binds in an iterator survive a yield in the arm
//! rule: The compiler translates the body into the equivalent state-machine implementation of `IEnumerator<T>`
//! cites: 29.3
//! expect: run
//! output: 5,2,3 10000000000
module Conf;

import System;
import System.Collections.Generic;

public record Pt(X: int, Y: int, Z: int);
public choice Opt
  Empty,
  Some(P: Pt, L: long);
end Opt;
public class Program
  public static method Show(p: Pt): string => $"{p.X},{p.Y},{p.Z}";
  public static method Smash(n: int): long
    var a := long(n) + 123456789L;
    var b := a * 3L;
    var c := b + a;
    if n > 0 then return Smash(n - 1) + c; end;
    return c;
  end Smash;
  public static method Step(i: int): IEnumerable<int>
    yield return 0;
    var c: Opt := Opt.Some(new Pt(i, 2, 3), 10000000000L);
    case c of
      Opt.Some(var p, var l) => do
        yield return 1;
        Console.WriteLine($"{Show(p)} {l}");
      end,
      _ => Console.WriteLine("no")
    end;
  end Step;
  public static method Main(): int
    for var q in Step(5) do _ := Smash(20); end;
    return 0;
  end Main;
end Program;
