//! case: s14_2_6722
//! doc: spec
//! section: 14.2
//! title: a bound on the enclosing class's type parameter binds the
//!   instantiation the bound names
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: h!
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
public class Holder<E> where E: IGet<string>
  private _e: E;
  public constructor(e: E)
    _e := e;
  end constructor;
  public method Run(): string
    return _e.Get("h");
  end Run;
end Holder;
public class Prog
  public static method Main()
    var c := new CSI();
    var h := new Holder<CSI>(c);
    Console.WriteLine(h.Run());
  end Main;
end Prog;
