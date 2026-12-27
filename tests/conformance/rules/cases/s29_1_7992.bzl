//! case: s29_1_7992
//! doc: spec
//! section: 29.1
//! title: two loops over an object whose enumerator is a cursor both see every element
//! rule: A class that keeps the position in its own fields moves them to a cursor class, which
//!   may be nested (§11.6), and returns `new Cursor(this)`
//! cites: 29.1, 29.2
//! expect: run
//! output: 0
//!   10
//!   cursor closed
//!   0
//!   10
//!   cursor closed
//!   after
//!   bag closed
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
    using var b := new Bag(2);
    for var x in b do
      Console.WriteLine(x);
    end for;
    for var x in b do
      Console.WriteLine(x);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
