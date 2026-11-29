//! case: s21_4_9907
//! doc: spec
//! section: 21.4
//! title: the element type of a generic user source is its IEnumerable argument, not its
//!   own T
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 29.2, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: GS<string> implements IEnumerable<int>, so the element type is int (§29.2), and int is not
// trace: implicitly convertible to string (§5.1)

public class EnI: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnI;
public class GS<T>: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end GS;
public class Program
  public static method Main()
    using var g := new GS<string>();
    for var x: string in g do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
