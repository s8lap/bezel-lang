//! case: s21_4_9916
//! doc: spec
//! section: 21.4
//! title: an element type inherited through a base class converts to a long annotation
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 29.2, 5.1
//! expect: run
//! stdout: 6
module Conf;
// trace: B2 inherits A: IEnumerable<int>, so the element type is int (§29.2); int converts to long
// trace: (§5.1): 1 + 2 + 3 = 6

public class EnI: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnI;
public class A: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end A;
public class B2: A
  public constructor() base(); end constructor;
end B2;
public class Program
  public static method Main()
    using var s := new B2();
    var n: long := 0;
    for var x: long in s do
      n := n + x;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
