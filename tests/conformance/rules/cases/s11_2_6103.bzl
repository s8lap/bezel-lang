//! case: s11_2_6103
//! doc: spec
//! section: 11.2
//! title: a class that lists IList<int> but declares only GetEnumerator does not implement the interface
//! rule: A class implements an interface implicitly: by declaring matching public members
//! cites: 11.2, 14.2, 12.5; stdlib 4.1
//! expect: reject
//! diagnostic: does not implement
//! notes: Harvested from rev-m65 (#10639): the issue's literal repro; IList<T> declares Count, IsReadOnly,
//!   the indexer, Add, Clear, Contains, Remove and Insert beyond the enumeration member (stdlib 4.1).
module Conf;

public class MyEnum: IEnumerator<int>
  private _i: int := 0;

  public constructor() end constructor;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;

  public property Current: int => _i;
end MyEnum;

public class MyL: IList<int>
  public method GetEnumerator(): owned IEnumerator<int>
    return new MyEnum();
  end GetEnumerator;
end MyL;

public class Program
  public static method Main(): int
    var l := new MyL();
    var t := 0;
    for var x in l do
      t := t + x;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
