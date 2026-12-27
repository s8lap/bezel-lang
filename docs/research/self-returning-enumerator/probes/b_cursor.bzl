module Conf;

public class Cursor: IEnumerator<int>
  private _src: Bag;
  private _i: int := -1;
  public constructor(src: Bag) _src := src; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _src.Size;
  end MoveNext;
  public property Current: int => _i * 10;
  destructor Console.WriteLine("cursor closed"); end destructor;
end Cursor;

public class Bag: IEnumerable<int>
  public Size: int;
  public constructor(size: int) Size := size; end constructor;
  public method GetEnumerator(): owned IEnumerator<int> => new Cursor(this);
  destructor Console.WriteLine("bag closed"); end destructor;
end Bag;

public class Program
  public static method Main()
    using var b := new Bag(2);
    for var x in b do Console.WriteLine(x); end for;
    for var x in b do Console.WriteLine(x); end for;
    for var x in new Bag(1) do Console.WriteLine(x); end for;
  end Main;
end Program;
