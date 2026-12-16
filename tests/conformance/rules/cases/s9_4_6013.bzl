//! case: s9_4_6013
//! doc: spec
//! section: 9.4
//! title: a constrained generic method reading a class instance's payload length sums the lengths
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 690
//! notes: Harvested from the #10515 review (rev-m179, probe c2_CD, a clean-on-both twin; the file's unused sibling
//!   records dropped). The class twin of s9_4_6012: a class is not a value kind, so §9.4 does not apply to its
//!   member body, and the program must behave the same.
module Conf;
// trace: Same arithmetic as s9_4_6012: Take returns len("a{i}"): 690.

public interface IGet
  method Get(): string;
end IGet;

public class CD: IGet
  public N: int;
  public S: string;

  public constructor(n: int, s: string)
    this.N := n;
    this.S := s;
  end constructor;

  public method Get(): string
    return this.S;
  end Get;
end CD;

public class Program
  public static method Take<T>(e: T): int where T: IGet
    return e.Get().Length;
  end Take;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new CD(i, $"a{i}");
      total := total + Take<CD>(d);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
