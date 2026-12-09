//! case: l2_8_8451
//! doc: stdlib
//! section: 2.8
//! title: a primitive or string is admitted at a class bound spelled with its own type
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: run
//! output: 15
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Admitting control for the refusal cases of this batch: each type argument sits at a bound spelled with its own type. Spec 14.2 decides admission.
module Conf;
// trace: Pair<int,int>: T=int conforms to IComparable<int> and U=int so the bound IComparable<U> is IComparable<int>. Cmp<string>: string conforms to IComparable<string>. Eq<char>: char conforms to IEquatable<char>. Pair<string,string> and Pair<double,double> likewise. x fields are 1,2,3,4,5, so the sum is 15.
public class Pair<T, U> where T: IComparable<U>
  public x: int;
  public constructor(v: int)
    this.x := v;
  end constructor;
end Pair;
public class Cmp<T> where T: IComparable<T>
  public x: int;
  public constructor(v: int)
    this.x := v;
  end constructor;
end Cmp;
public class Eq<T> where T: IEquatable<T>
  public x: int;
  public constructor(v: int)
    this.x := v;
  end constructor;
end Eq;
public class Program
  public static method Main()
    var a := new Pair<int, int>(1);
    var b := new Cmp<string>(2);
    var c := new Eq<char>(3);
    var d := new Pair<string, string>(4);
    var e := new Pair<double, double>(5);
    Console.WriteLine(a.x + b.x + c.x + d.x + e.x);
  end Main;
end Program;
