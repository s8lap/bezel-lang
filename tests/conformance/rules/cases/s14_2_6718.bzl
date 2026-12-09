//! case: s14_2_6718
//! doc: spec
//! section: 14.2
//! title: a closed bound on a derived class binds the instantiation its
//!   base class implements
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: x!
//! notes: Harvested from the rev-m30 review (#10457, #10458).
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class B: IGet<string>, IGet<int>
  public method Get(x: string): string
    return x + "!";
  end Get;
  public method Get(x: int): int
    return x + 1;
  end Get;
end B;
public class D: B
end D;
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    for var i in 0..<200 do
      var d := new D();
      if i = 199 then
        Console.WriteLine(DS<D>(d));
      end if;
    end for;
  end Main;
end Prog;
