//! case: s14_2_5302
//! doc: spec
//! section: 14.2
//! title: a primitive satisfies a built-in interface bound its declaration lists
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to
//!   `IFoo` per the rule above.
//! cites: 14.1
//! expect: run
//! output: 1
//! issue: 10149
//! notes: 14.2 rule 5: `int` conforms to IComparable<int>. Admitted on the base and
//!   tip.
module M;
public class Util
  public static method Pick<T>(x: int): int where T: IComparable<int>
    return x;
  end Pick;
end Util;
public class Program
  public static method Main()
    Console.WriteLine(Util.Pick<int>(1));
  end Main;
end Program;
