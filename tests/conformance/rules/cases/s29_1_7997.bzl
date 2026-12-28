//! case: s29_1_7997
//! doc: spec
//! section: 29.1
//! title: a static iterator method with an owned source ends the source with the loop
//! rule: A static iterator method that takes the source as an `owned` parameter (§29.8) ends it
//!   with the loop.
//! cites: 29.1, 29.8
//! expect: run
//! output: line 1
//!   line 2
//!   line 3
//!   reader closed
//!   after
module Conf;

public class Reader
  private _n: int := 0;

  public constructor()
  end constructor;

  public method Next(): string?
    _n := _n + 1;
    if _n > 3 then return null; end if;
    return $"line {_n}";
  end Next;

  public method Lines(): IEnumerable<string>
    var s := Next();
    while s <> null do
      yield return s;
      s := Next();
    end while;
  end Lines;

  destructor
    Console.WriteLine("reader closed");
  end destructor;
end Reader;

public class Program
  static method LinesOf(owned r: Reader): IEnumerable<string>
    for var s in r.Lines() do
      yield return s;
    end for;
  end LinesOf;

  public static method Main()
    for var s in LinesOf(new Reader()) do
      Console.WriteLine(s);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
