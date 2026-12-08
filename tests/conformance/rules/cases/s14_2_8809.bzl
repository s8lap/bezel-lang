//! case: s14_2_8809
//! doc: spec
//! section: 14.2
//! title: a bound call composed through a generic caller instantiating the
//!   callee at its own parameter
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 14.1
//! expect: run
//! stdout: z
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d02).
module Conf;
// trace: Outer<string>: g is G<string>, which lists IGet<string> (X=string). Inner<G<string>,string>(g,"z") calls e.Get("z"); G.Get returns its argument, "z".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class G<X>: IGet<X>
  public method Get(x: X): X
    return x;
  end Get;
end G;
public class Prog
  public static method Inner<E, A>(e: E, a: A): A where E: IGet<A>
    return e.Get(a);
  end Inner;
  public static method Outer<F>(f: F): F
    var g := new G<F>();
    return Inner<G<F>, F>(g, f);
  end Outer;
  public static method Main()
    Console.WriteLine(Outer<string>("z"));
  end Main;
end Prog;
