//! case: s29_2_9411
//! doc: spec
//! section: 29.2
//! title: string-element sources over two enumerator classes beside a class-element decoy, 200 iterations
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 28.2
//! expect: run
//! output: 1600
//! notes: Harvested from the #9858 review (r43-rev-c278-9858, probe e1). SA yields "a" twice (length
//!   sum 2), SB yields "bb" three times (length sum 6). Per even k: the typed local holds
//!   Src(false), so SA, 2; the fresh Src(true), so SB, 6; 8 in all. Per odd k: Src(true), 6;
//!   Src(false), 2; 8 in all. 200 x 8 = 1600. ItemDecoy is an enumerator of a class element type
//!   that is never returned. Base: 2200. Green on staging (fix #9858).
module Conf;
public class Item
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Item;
public class ItemDecoy: IEnumerator<Item>
  private owned _it: Item := new Item("z");
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: Item => _it;
end ItemDecoy;
public class SA: IEnumerator<string>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: string => "a";
end SA;
public class SB: IEnumerator<string>
  private _i: int := 0;
  private _x: int := 7;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "bb";
end SB;
public class Src: IEnumerable<string>
  private _b: bool;
  public constructor(b: bool) _b := b; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    if _b then return new SB(); end;
    return new SA();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var k := 0;
    var tot := 0;
    while k < 200 do
      using var a: IEnumerable<string> := new Src(k mod 2 = 1);
      for var s in a do tot := tot + s.Length; end for;
      for var s in new Src(k mod 2 = 0) do tot := tot + s.Length; end for;
      k := k + 1;
    end while;
    Console.WriteLine(tot);
  end Main;
end Program;
