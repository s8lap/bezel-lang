//! case: s29_7_9960
//! doc: spec
//! section: 29.7
//! title: disposing a partly consumed iterator runs its finally over a captured function local once
//! rule: A second `Dispose()` is observable and is a no-op
//! cites: 29.7, 27.5
//! expect: run
//! output: 2\n3\nfin 8\nend
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Gen(): IEnumerable<int>
    var f := Program.Mk(1);
    try
      yield return f();
      var g := lambda() => do f := Program.Mk(2); return f(); end;
      yield return g();
      yield return f();
    finally
      f := Program.Mk(7);
      Console.WriteLine($"fin {f()}");
    end;
  end Gen;
  public static method Main(): int
    using var s := Program.Gen();
    var e := s.GetEnumerator();
    if e.MoveNext() then Console.WriteLine(e.Current); end if;
    if e.MoveNext() then Console.WriteLine(e.Current); end if;
    e.Dispose();
    e.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
