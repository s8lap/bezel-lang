//! case: s8_3_9920
//! doc: spec
//! section: 8.3
//! title: a record method that calls this.Equals compares field by field
//! rule: Field-by-field value equality
//! cites: 8.3
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe d_dictkey). A positional record's default
//!   Equals is field by field, so the equal-valued argument gives True and the one differing in a gives
//!   False.
module Conf;

public record Key(a: int, b: string)
  public method Same(o: Key): bool => this.Equals(o);
end Key;

public class Program
  public static method Main(): int
    var k := new Key(1, "x");
    Console.WriteLine(k.Same(new Key(1, "x")));
    Console.WriteLine(k.Same(new Key(2, "x")));
    return 0;
  end Main;
end Program;
