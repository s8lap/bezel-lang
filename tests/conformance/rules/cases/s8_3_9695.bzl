//! case: s8_3_9695
//! doc: spec
//! section: 8.3
//! title: a borrowed parameter passed to Equals is compared and not released
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.3, 28.3
//! expect: run
//! output: False
//!   True
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probe p18_borrowparam, admitting control). The
//!   argument is a borrowed parameter, not a fresh temporary, so a fix that releases temporaries must
//!   leave it alone: the caller's handles are still live and are disposed once by their using scopes.
//!   Same(a, b) is False for distinct objects, Same(a, a) is True.
module Conf;

import System.Serialization;

public class Program
  public static method Same(d: BinarySerializer, x: BinarySerializer): bool
    return d.Equals(x);
  end Same;

  public static method Main()
    using var a := new BinarySerializer();
    using var b := new BinarySerializer();
    Console.WriteLine(Same(a, b));
    Console.WriteLine(Same(a, a));
  end Main;
end Program;
