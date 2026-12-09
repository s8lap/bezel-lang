//! case: s14_2_6726
//! doc: spec
//! section: 14.2
//! title: a closed bound call made inside a lambda in the generic body
//!   binds the instantiation the bound names
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1, 27.5
//! expect: run
//! output: l!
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
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    var f := lambda(s: string) => e.Get(s);
    return f("l");
  end DS;
  public static method Main()
    var c := new CSI();
    Console.WriteLine(DS<CSI>(c));
  end Main;
end Prog;
