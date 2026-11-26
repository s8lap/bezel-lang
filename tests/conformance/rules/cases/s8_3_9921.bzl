//! case: s8_3_9921
//! doc: spec
//! section: 8.3
//! title: a record method that calls this.GetHashCode agrees with the external call and across equal values
//! rule: `GetHashCode` must satisfy: if `a.Equals(b)` then `a.GetHashCode() = b.GetHashCode()`.
//! cites: 8.3
//! expect: run
//! output: True
//!   True
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe d_dictkey). The two records are equal by
//!   8.3, so their hashes are equal whichever spelling reads them: True, True.
module Conf;

public record Key(a: int, b: string)
  public method Hash(): int => this.GetHashCode();
end Key;

public class Program
  public static method Main(): int
    var k := new Key(1, "x");
    var k2 := new Key(1, "x");
    Console.WriteLine(k.Hash() = k2.Hash());
    Console.WriteLine(k.Hash() = k2.GetHashCode());
    return 0;
  end Main;
end Program;
