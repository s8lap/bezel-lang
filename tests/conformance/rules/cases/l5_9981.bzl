//! case: l5_9981
//! doc: stdlib
//! section: 5
//! title: Max with an int selector inside a generic method bound by IComparable<U> returns the greatest
//!   key
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9374 review (r43-rev-m221-9374, probe o1_int). H forwards its selector to
//!   Max<U>, with U constrained to IComparable<U> in H itself so the call is legal for any such U. For
//!   the strings a, bbb, cc and the selector Length, U is int: the greatest selected key is 3.
module Conf;

public class Program
  static method H<T, U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> => a.Max(f);

  public static method Main()
    var a := new Array<string>();
    a.Add("a");
    a.Add("bbb");
    a.Add("cc");
    Console.WriteLine(H(a, lambda(s) => s.Length));
  end Main;
end Program;
