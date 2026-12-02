//! case: s5_1_0914
//! doc: spec
//! section: 5.1
//! title: a user interface extending IList<int> converts implicitly to IEnumerable<int> and IList<int>
//! rule: **interface to extended interface**, directly or transitively;
//! cites: 11.2
//! expect: accept
//! notes: Harvested from rev-c55 (#10146). Admitting twin of s5_1_0913 on the fix arm.
module Conf;
// trace: IMine extends IList<int> directly, and IList<int> extends IEnumerable<int> (stdlib), so IMine converts to IList<int> (direct) and to IEnumerable<int> (transitive) by the 5.1 extended-interface row.
import System.Collections.Generic;

public interface IUser
  method Id(): int;
end IUser;

public interface IMine: IList<int>
  method Extra(): int;
end IMine;

class U
  public static method F(m: IMine): int
    var x: IEnumerable<int> := m;
    var y: IList<int> := m;
    return 0;
  end F;
end U;
