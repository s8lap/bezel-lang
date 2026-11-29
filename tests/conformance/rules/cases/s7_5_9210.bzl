//! case: s7_5_9210
//! doc: spec
//! section: 7.5
//! title: inside an async body a ?. call on a null receiver never constructs its IEnumerable argument
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 28.3.11, 7.7
//! expect: run
//! output: 50300
//!   D=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe ia_enum_nn1), loop trimmed to
//!   100 rounds with the made/destroyed counters kept.
module Conf;
public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool _i := _i + 1; return _i <= 4; end MoveNext;
  public property Current: int => _i;
end TEnum;
public class TSource: IEnumerable<int>
  public static D: int := 0;
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int> return new TEnum(); end GetEnumerator;
  destructor TSource.D := TSource.D + 1; end destructor;
end TSource;
public class Holder
  public constructor() end constructor;
  public method E(v: IEnumerable<int>): int return v.Count(); end E;
end Holder;
public class Program
  public static method Stat()
    Console.WriteLine("D=" + TSource.D.ToString());
  end Stat;
  public static async method Inner(): Task<int>
    return 1;
  end Inner;
  public static async method Asy(h: Holder?, a: Holder?): Task<int>
    var n := 0;
    for var i in 0..<100 do
      var r: Holder? := null;
      if i mod 2 = 1 then r := a; else r := h; end if;
      var k := await Inner();
      n := n + k + (r?.E(new TSource()) ?? 1000);
    end for;
    return n;
  end Asy;
  public static method Main()
    var h: Holder? := null;
    var a: Holder? := new Holder();
    using var t := Asy(h, a);
    Console.WriteLine(t.Result);
    Stat();
  end Main;
end Program;
