//! case: s29_2_9004
//! doc: spec
//! section: 29.2
//! title: a string Current computed afresh by its getter is read after each MoveNext
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 29.11, 28.9
//! expect: run
//! stdout: 3 f1 f3 f2 3 f1,f2,f3,
//! issue: 9903
module Conf;
// trace: FEn.Current builds _p + _i.ToString() on every read: after MoveNext i = 1, 2, 3 the elements are
// trace: f1, f2, f3; Count 3, First f1, Last f3, ElementAt(1) f2, ToArray().Count 3, the for-in joins
// trace: "f1,f2,f3,".

public class En: IEnumerator<string>
  private _i: int := 0;
  private _p: string;
  public constructor(p: string) _p := p; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _p + _i.ToString();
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
