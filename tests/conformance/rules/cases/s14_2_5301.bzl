//! case: s14_2_5301
//! doc: spec
//! section: 14.2
//! title: a built-in generic at a built-in interface bound conforms when its declaration lists the interface
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to
//!   `IFoo` per the rule above.
//! cites: 14.1
//! expect: run
//! output: 1
//! issue: 10149
//! notes: Array<int> conforms to IEnumerable<int> (14.2 rule 1, read from the
//!   standard-library declaration). Admitted on the base and tip.
module M;
public class Util
  public static method Pick<T>(x: int): int where T: IEnumerable<int>
    return x;
  end Pick;
end Util;
public class Program
  public static method Main()
    Console.WriteLine(Util.Pick<Array<int>>(1));
  end Main;
end Program;
