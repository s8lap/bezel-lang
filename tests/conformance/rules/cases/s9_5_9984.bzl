//! case: s9_5_9984
//! doc: spec
//! section: 9.5
//! title: a with over a built-in class (StringBuilder) is rejected as class-typed
//! rule: A `with` expression whose source is class-typed is a **compile error naming this rule**
//! cites: 9.5, 22.11
//! expect: reject
//! diagnostic: class-typed
//! notes: Harvested from the #9445 review (r43-rev-m175-9445, probe p4). `StringBuilder` is a stdlib class
//!   (stdlib 3.1), so the source is class-typed whatever its members are named. The accepting twins are
//!   s9_5_9980..9983 (built-in records).
module Conf;

public class Program
  public static method Main(): int
    var sb := new StringBuilder();
    var s2 := sb with(Length := 2);
    return 0;
  end Main;
end Program;
