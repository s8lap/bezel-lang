//! case: s29_2_9005
//! doc: spec
//! section: 29.2
//! title: a string Current returned from a backing field is read after each MoveNext
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 29.11, 28.9
//! expect: run
//! stdout: 3 fb1 fb3 fb2 3 fb1,fb2,fb3,
//! issue: 9903
module Conf;
// trace: BEn.MoveNext stores _p + "b" + _i.ToString() into _s and Current returns _s: the elements are
// trace: fb1, fb2, fb3; Count 3, First fb1, Last fb3, ElementAt(1) fb2, ToArray().Count 3, the for-in
// trace: joins "fb1,fb2,fb3,".

public class En: IEnumerator<string>
  private _i: int := 0;
  private _p: string;
  private _s: string := "";
  public constructor(p: string) _p := p; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    _s := _p + "b" + _i.ToString();
    return true;
  end MoveNext;
  public property Current: string => _s;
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
