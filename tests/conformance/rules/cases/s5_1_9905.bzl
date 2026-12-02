//! case: s5_1_9905
//! doc: spec
//! section: 5.1
//! title: a heap array converts to the builtin list interface it implements beside a user extension of it
//! rule: a type to an interface it implements or conforms to
//! cites: 5.1, 4.4
//! expect: accept
//! issue: 10131
//! notes: Harvested from rev-c50 (#10131) (h14). 
module Conf;
// trace: stdlib 4.4 declares `class Array<T>: IList<T>`, so Array<int> implements IList<int> (§14.2 rule 1) and converts by §5.1; the user interface IMine: IList<int> must not capture the conversion (the issue's regression direction). The Object local is the any-type-to-Object conversion.

public interface IMine: IList<int>
  method Extra(): int;
end IMine;

public class C
  public static method F(a: Array<int>): int
    var l: IList<int> := a;
    var o: Object := a;
    return l.Count;
  end F;
end C;
