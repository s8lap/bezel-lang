//! case: s14_2_6717
//! doc: spec
//! section: 14.2
//! title: a closed bound on a class listing IGet<string> and IGet<int>
//!   binds the named one, in either order
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: x!
//!   15
//! notes: Harvested from the rev-m30 review (#10457, #10458).
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CSI: IGet<string>, IGet<int>
  public method Get(x: string): string
    return x + "!";
  end Get;
  public method Get(x: int): int
    return x + 1;
  end Get;
end CSI;
public class CIS: IGet<int>, IGet<string>
  public method Get(x: int): int
    return x + 10;
  end Get;
  public method Get(x: string): string
    return x + "?";
  end Get;
end CIS;
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  static method DI<E>(e: E): int where E: IGet<int>
    return e.Get(5);
  end DI;
  public static method Main()
    for var i in 0..<200 do
      var a := new CSI();
      var b := new CIS();
      if i = 199 then
        Console.WriteLine(DS<CSI>(a));
        Console.WriteLine(DI<CIS>(b));
      end if;
    end for;
  end Main;
end Prog;
