//! case: s5_1_0913
//! doc: spec
//! section: 5.1
//! title: a built-in interface value does not implicitly convert to an unrelated user interface
//! rule: The following conversions are implicit, and the term *implicit conversion* throughout this document
//! cites: 11.2
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from rev-c55 (#10146); paired with s5_1_0914 (a user interface extending IList<int> converts to IList<int>). Rejects the program the pre-fix compiler admitted.
module Conf;
// trace: IUser neither is IList<int> nor extends it, and IList<int> does not extend IUser. None of 5.1's rows (identity, base class, Object, implemented interface, interface to extended interface, constraint bound, variance) relates the two, so the initializer is rejected.
import System.Collections.Generic;

public interface IUser
  method Id(): int;
end IUser;

public interface IMine: IList<int>
  method Extra(): int;
end IMine;

class U
  public static method F(m: IList<int>): int
    var x: IUser := m;
    return 0;
  end F;
end U;
