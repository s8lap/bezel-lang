//! case: l5_9920
//! doc: stdlib
//! section: 5
//! title: Concat accepts an Array<long> argument on an Array<long> receiver
//! rule: public method Concat(other: IEnumerable<T>): IEnumerable<T>;
//! cites: 5, 4.4
//! expect: run
//! stdout: 3
//! notes: Accepting twin of s12_9_9900 (the element types are identical, so the argument is an IEnumerable<T>
//!   exactly). Trace: [1] concat [2, 3] has 3 elements.
module Conf;

public class Program
  public static method Main()
    var a := new Array<long>();
    a.Add(1);
    var b := new Array<long>();
    b.Add(2);
    b.Add(3);
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
