//! case: s14_2_8808
//! doc: spec
//! section: 14.2
//! title: a bound IGet<Box<U>> call returns the nested generic argument
//! rule: Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! stdout: n
//! issue: 10079
//! notes: Harvested from the rev-erasedT-c review (corpus-candidates, d01).
module Conf;
// trace: E=CB, U=string, bound IGet<Box<string>>; CB.Get returns its argument; .Item of Box<string>("n") is "n".

public interface IGet<T>
  method Get(x: T): T;
end IGet;
public record Box<V>(Item: V);
public class CB: IGet<Box<string>>
  public method Get(x: Box<string>): Box<string>
    return x;
  end Get;
end CB;
public class Prog
  public static method F<E, U>(e: E, b: Box<U>): U where E: IGet<Box<U>>
    return e.Get(b).Item;
  end F;
  public static method Main()
    var b := new Box<string>("n");
    Console.WriteLine(F<CB, string>(new CB(), b));
  end Main;
end Prog;
