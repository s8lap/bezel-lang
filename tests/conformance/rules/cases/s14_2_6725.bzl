//! case: s14_2_6725
//! doc: spec
//! section: 14.2
//! title: a bound IGet<Box<string>> on a class that also lists IGet<int>
//!   binds the constructed instantiation
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.1
//! expect: run
//! output: bx
//! notes: Harvested from the rev-m30 review (#10457, #10458).
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Box<V>
  public V: V;
  public constructor(v: V)
    V := v;
  end constructor;
end Box;
public class CB: IGet<Box<string>>, IGet<int>
  public method Get(x: Box<string>): Box<string>
    return x;
  end Get;
  public method Get(x: int): int
    return x + 1;
  end Get;
end CB;
public class Prog
  static method DB<E>(e: E, b: Box<string>): string where E: IGet<Box<string>>
    return e.Get(b).V;
  end DB;
  public static method Main()
    for var i in 0..<200 do
      using var b := new Box<string>("bx");
      var c := new CB();
      if i = 199 then
        Console.WriteLine(DB<CB>(c, b));
      end if;
    end for;
  end Main;
end Prog;
