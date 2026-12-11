//! case: s14_2_9605
//! doc: spec
//! section: 14.2
//! title: a class bound T: INumber<U> admits Pair<int, int> and Pair<double, double>
//! rule: a witness is matched by its exact substituted signature ... `where T: IFoo` admits
//!   exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, stdlib 2.19
//! expect: run
//! stdout: 2
//! notes: Harvested from rev-m98 (#10564, 10564_admit_class_dependent_bound). Admitting twin of
//!   the class-bound reject case.
module Conf;
// trace: Pair<int, int> gives INumber<int>, satisfied by int; Pair<double, double> gives
//   INumber<double>, satisfied by double. Each Z() returns 1, so 1 + 1 = 2 is printed.
public class Pair<T, U> where T: INumber<U> where U: INumber<U>
  public method Z(): int
    return 1;
  end Z;
end Pair;
public class Program
  public static method Main()
    var p := new Pair<int, int>();
    var q := new Pair<double, double>();
    Console.WriteLine(p.Z() + q.Z());
  end Main;
end Program;
