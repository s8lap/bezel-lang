//! case: s36_6_7990
//! doc: spec
//! section: 36.6
//! title: an asynchronous enumerator may not be the object it is asked of
//! rule: Returning a borrow — `this`, a bare field or property read, a plain parameter, a
//!   captured binding — is a compile error
//! cites: 36.6, 30.7
//! expect: reject
//! diagnostic: borrow
module Conf;

public class Ticks: IAsyncEnumerable<int>, IAsyncEnumerator<int>
  private _i: int := 0;

  public constructor()
  end constructor;

  public method GetAsyncEnumerator(token: CancellationToken := CancellationToken.None): owned IAsyncEnumerator<int>
    return this;
  end GetAsyncEnumerator;

  public async method MoveNextAsync(): Task<bool>
    _i := _i + 1;
    return _i < 3;
  end MoveNextAsync;

  public property Current: int => _i;
end Ticks;

public class Program
  public static method Main()
    using var t := new Ticks();
    Console.WriteLine(t.Current);
  end Main;
end Program;
