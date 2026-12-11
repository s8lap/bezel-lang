//! case: s5_1_9601
//! doc: spec
//! section: 5.1
//! title: an int, null and an int? stored into the slots of an Array<int?> by indexer-set read
//!   back as stored
//! rule: For any type `T`, `T` implicitly converts to `T?`
//! cites: 5.1, 7.2, 4.4
//! expect: run
//! stdout: 200
//! notes: Harvested from rev-m109 (concrete indexer-set control for the #10497 review; green on
//!   base and tip). Loop of 200 iterations, so the stdout is the count of iterations whose
//!   three reads all hold.
module Conf;
// trace: new Array<int?>(3, null) has Count 3 and every slot null (stdlib Array<T> (size, fill)).
//   a[0] := 42 converts int to int? (5.1): a[0]! is 42. a[1] := null leaves null: a[1] = null.
//   a[2] := x with x an int? holding 7: a[2]! is 7. The condition holds on every iteration so t
//   is 200.
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var a := new Array<int?>(3, null);
      a[0] := 42;
      a[1] := null;
      var x: int? := 7;
      a[2] := x;
      if a[0]! = 42 and a[1] = null and a[2]! = 7 then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
