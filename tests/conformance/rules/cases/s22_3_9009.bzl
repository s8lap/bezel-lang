//! case: s22_3_9009
//! doc: spec
//! section: 22.3
//! title: a ref argument of type int is rejected where the parameter referent is a type parameter
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3, 14.2
//! expect: reject
//! diagnostic: referent
//! issue: 10877
//! notes: Harvested from the rv-9984 review (probe g01b).
module Conf;
public class Program
  static method Run<T>(f: (ref T) -> T, v: T): T
    var i: int := 7;
    return f(ref i);
  end Run;
  public static method Main(): int
    Console.WriteLine(Run<string>(lambda(ref x: string) => x, "a"));
    return 0;
  end Main;
end Program;
