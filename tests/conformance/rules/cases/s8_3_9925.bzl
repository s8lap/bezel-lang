//! case: s8_3_9925
//! doc: spec
//! section: 8.3
//! title: an extension over a record that calls this.Equals compares field by field
//! rule: Field-by-field value equality
//! cites: 8.3, 26.2
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe e_ext). The extension body's `this` is the
//!   record: True, False.
module Conf;

public record R(v: int)
end R;

extension R
  public method EqTo(o: R): bool => this.Equals(o);
end extension;

public class Program
  public static method Main(): int
    var r := new R(3);
    Console.WriteLine(r.EqTo(new R(3)));
    Console.WriteLine(r.EqTo(new R(4)));
    return 0;
  end Main;
end Program;
