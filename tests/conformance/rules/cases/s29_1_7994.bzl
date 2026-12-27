//! case: s29_1_7994
//! doc: spec
//! section: 29.1
//! title: an enumerator that is asked of a fresh object holds that object
//! rule: A loop keeps a fresh source until its enumerator is disposed (§29.2), and an
//!   enumerator that is asked of a fresh object holds that object (§39.4).
//! cites: 29.1, 39.4
//! expect: run
//! output: 0
//!   10
//!   cursor closed
//!   bag closed
//!   after
module Conf;

public class Cursor: IEnumerator<int>
  private _src: Bag;
  private _i: int := -1;

  public constructor(src: Bag)
    _src := src;
  end constructor;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _src.Size;
  end MoveNext;

  public property Current: int => _i * 10;

  destructor
    Console.WriteLine("cursor closed");
  end destructor;
end Cursor;

public class Bag: IEnumerable<int>
  public readonly Size: int;

  public constructor(size: int)
    Size := size;
  end constructor;

  public method GetEnumerator(): owned IEnumerator<int> => new Cursor(this);

  destructor
    Console.WriteLine("bag closed");
  end destructor;
end Bag;

public class Program
  public static method Main()
    do
      using var e := new Bag(2).GetEnumerator();
      while e.MoveNext() do
        Console.WriteLine(e.Current);
      end while;
    end;
    Console.WriteLine("after");
  end Main;
end Program;
