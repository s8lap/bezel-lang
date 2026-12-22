//! case: s29_3_9946
//! doc: spec
//! section: 29.3
//! title: an out using variable in an iterator survives a yield and is disposed after it
//! rule: The compiler translates the body into the equivalent state-machine implementation of `IEnumerator<T>`
//! cites: 29.3
//! expect: run
//! output: 5\n~5
module Conf;

import System;
import System.Collections.Generic;

public class Res(a: int)
  public readonly property A: int := a;
  destructor
    Console.WriteLine($"~{A}");
  end destructor;
end Res;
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
    var s := new OwningStack<Res>();
    s.Push(new Res(i));
    if s.TryPop(out using var r) then
      yield return 1;
      Console.WriteLine(r.A);
    end;
    s.Dispose();
  end Step;
  public static method Main(): int
    for var q in Step(5) do _ := Smash(20); end;
    return 0;
  end Main;
end Program;
