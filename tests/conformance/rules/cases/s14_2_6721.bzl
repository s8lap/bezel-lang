//! case: s14_2_6721
//! doc: spec
//! section: 14.2
//! title: a null-conditional call through a closed bound on E? binds the
//!   named instantiation
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1, 7.5
//! expect: run
//! output: x!
//!   none
//!   15
//!   -1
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
  static method DS<E>(e: E?): string where E: IGet<string>
    return e?.Get("x") ?? "none";
  end DS;
  static method DI<E>(e: E?): int where E: IGet<int>
    return e?.Get(5) ?? -1;
  end DI;
  public static method Main()
    for var i in 0..<200 do
      var a := new CSI();
      var b := new CIS();
      if i = 199 then
        Console.WriteLine(DS<CSI>(a));
        Console.WriteLine(DS<CSI>(null));
        Console.WriteLine(DI<CIS>(b));
        Console.WriteLine(DI<CIS>(null));
      end if;
    end for;
  end Main;
end Prog;
