//! case: s29_2_9006
//! doc: spec
//! section: 29.2
//! title: a string auto-property Current assigned by MoveNext is read after each
//!   MoveNext
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 29.11, 28.9
//! expect: run
//! stdout: 3 fa1 fa3 fa2 3 fa1,fa2,fa3,
//! issue: 9903
module Conf;
// trace: AEn.MoveNext assigns Current := _p + "a" + _i.ToString() (constructor seeds ""): the elements
// trace: are fa1, fa2, fa3; Count 3, First fa1, Last fa3, ElementAt(1) fa2, ToArray().Count 3, the for-in
// trace: joins "fa1,fa2,fa3,".

public class En: IEnumerator<string>
  private _i: int := 0;
  private _p: string;
  public constructor(p: string)
    _p := p;
    Current := "";
  end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    Current := _p + "a" + _i.ToString();
    return true;
  end MoveNext;
  public property Current: string;
end En;
public class Src: IEnumerable<string>
  private _p: string;
  public constructor(p: string) _p := p; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new En(_p);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<100 do
      var v: IEnumerable<string> := new Src("f");
      var s := "";
      for var x in v do s := s + x + ","; end for;
      var arr := v.ToArray();
      line := v.Count().ToString() + " " + v.First() + " " + v.Last() + " " + v.ElementAt(1) + " " + arr.Count.ToString() + " " + s;
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
