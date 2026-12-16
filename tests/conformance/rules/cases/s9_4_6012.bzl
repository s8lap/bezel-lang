//! case: s9_4_6012
//! doc: spec
//! section: 9.4
//! title: a constrained generic method reading a by-value record's payload length sums the lengths
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 690
//! notes: Harvested from the #10515 review (rev-m179, probe c2_RA; the file's unused sibling records dropped). The
//!   record side of s9_4_6013's class twin.
module Conf;
// trace: Take returns len("a{i}"): 2 for i 0..9, 3 for 10..99, 4 for 100..199: 20 + 270 + 400 = 690.

public interface IGet
  method Get(): string;
end IGet;

public record RA(N: int, S: string): IGet
  public method Get(): string
    return this.S;
  end Get;
end RA;

public class Program
  public static method Take<T>(e: T): int where T: IGet
    return e.Get().Length;
  end Take;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var a := new RA(i, $"a{i}");
      total := total + Take<RA>(a);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
