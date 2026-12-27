//! case: s29_1_7996
//! doc: spec
//! section: 29.1
//! title: a second loop over an iterator method of a named reader goes on where the first stopped
//! rule: A source that can be read once may offer an iterator method instead, such as `Lines():
//!   IEnumerable<string>`.
//! cites: 29.1, 29.3
//! expect: run
//! output: header line 1
//!   rest line 2
//!   rest line 3
//!   reader closed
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
  public static method Main()
    using var r := new Reader();
    for var s in r.Lines() do
      Console.WriteLine($"header {s}");
      break;
    end for;
    for var s in r.Lines() do
      Console.WriteLine($"rest {s}");
    end for;
  end Main;
end Program;
