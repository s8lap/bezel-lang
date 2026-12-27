//! case: s29_1_7998
//! doc: spec
//! section: 29.1
//! title: a cursor class may be nested in the collection that it reads
//! rule: A class that keeps the position in its own fields moves them to a cursor class, which
//!   may be nested (§11.6), and returns `new Cursor(this)`
//! cites: 29.1, 11.6
//! expect: run
//! output: 22
//!   21
//!   12
//!   11
module Conf;

public class Countdown: IEnumerable<int>
  private readonly _from: int;

  public constructor(from: int)
    _from := from;
  end constructor;

  public method GetEnumerator(): owned IEnumerator<int> => new Cursor(this);

  private class Cursor: IEnumerator<int>
    private readonly _source: Countdown;
    private _step: int := 0;

    public constructor(source: Countdown)
      _source := source;
    end constructor;

    public method MoveNext(): bool
      _step := _step + 1;
      return _step <= _source._from;
    end MoveNext;

    public property Current: int
      get => do
        if _step < 1 or _step > _source._from then
          throw new InvalidOperationException("no current element");
        end if;
        return _source._from - _step + 1;
      end;
    end Current;
  end Cursor;
end Countdown;

public class Program
  public static method Main()
    using var c := new Countdown(2);
    for var x in c do
      for var y in c do
        Console.WriteLine(x * 10 + y);
      end for;
    end for;
  end Main;
end Program;
