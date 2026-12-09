//! case: s14_2_6719
//! doc: spec
//! section: 14.2
//! title: a bound on IChild<string> reaches the inherited IGet<string>
//!   member despite a second IGet<int>
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1, 11.2
//! expect: run
//! output: xgo
//! notes: Harvested from the rev-m30 review (#10457, #10458).
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IChild<T>: IGet<T>
  method Other(): T;
end IChild;
public class C: IChild<string>, IGet<int>
  public method Get(x: string): string
    return x + "g";
  end Get;
  public method Other(): string
    return "o";
  end Other;
  public method Get(x: int): int
    return x + 1;
  end Get;
end C;
public class Prog
  static method Go<E>(e: E): string where E: IChild<string>
    return e.Get("x") + e.Other();
  end Go;
  public static method Main()
    for var i in 0..<200 do
      var c := new C();
      if i = 199 then
        Console.WriteLine(Go<C>(c));
      end if;
    end for;
  end Main;
end Prog;
