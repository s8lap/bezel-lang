//! case: s14_2_6724
//! doc: spec
//! section: 14.2
//! title: an interface-typed substitution IChild<string> or IGet<string>
//!   satisfies a bound IGet<string>
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: xg
//!   xg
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
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    for var i in 0..<200 do
      var c := new C();
      var ic: IChild<string> := c;
      var ig: IGet<string> := c;
      if i = 199 then
        Console.WriteLine(DS<IChild<string>>(ic));
        Console.WriteLine(DS<IGet<string>>(ig));

      end if;
    end for;
  end Main;
end Prog;
