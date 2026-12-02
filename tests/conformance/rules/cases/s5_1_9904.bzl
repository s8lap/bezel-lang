//! case: s5_1_9904
//! doc: spec
//! section: 5.1
//! title: a user interface converts to the builtin interface it extends
//! rule: interface to extended interface
//! cites: 5.1, 14.2
//! expect: accept
//! issue: 10131
//! notes: Harvested from rev-c50 (#10131) (h14). 
module Conf;
// trace: IMine lists IList<int> in its extension chain (§14.2 rule 3); §5.1: interface to extended interface, directly or transitively, is an implicit conversion. F binds the borrowed m to an IList<int> local and reads Count.

public interface IMine: IList<int>
end IMine;

public class C
  public static method F(m: IMine): int
    var l: IList<int> := m;
    return l.Count;
  end F;
end C;
