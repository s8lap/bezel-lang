//! case: s29_3_9949
//! doc: spec
//! section: 29.3
//! title: a type-pattern bind in an iterator survives a yield in the arm
//! rule: The compiler translates the body into the equivalent state-machine implementation of `IEnumerator<T>`
//! cites: 29.3
//! expect: run
//! output: 5,2,3
module Conf;

import System;
import System.Collections.Generic;

public record Pt(X: int, Y: int, Z: int);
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
    var o: Object := new Pt(i, 2, 3);
    case o of
      var p: Pt => do
        yield return 1;
        Console.WriteLine(Show(p));
      end,
      _ => Console.WriteLine("no")
    end;
  end Step;
  public static method Main(): int
    for var q in Step(5) do _ := Smash(20); end;
    return 0;
  end Main;
end Program;
