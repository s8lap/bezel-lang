//! case: s14_2_6723
//! doc: spec
//! section: 14.2
//! title: a bound reached through a type-parameter chain `where E: U` binds
//!   the instantiation U's bound names
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: c!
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
  static method DS<U, E>(e: E): string where U: IGet<string> where E: U
    return e.Get("c");
  end DS;
  public static method Main()
    Console.WriteLine(DS<CSI, CSI>(new CSI()));
  end Main;
end Prog;
