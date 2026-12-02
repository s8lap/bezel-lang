//! case: s14_2_9907
//! doc: spec
//! section: 14.2
//! title: a stdlib bound is satisfied by a primitive through its standard-library declaration
//! rule: A primitive conforms to the interfaces its standard-library declaration lists
//! cites: 14.2, 3.4
//! expect: accept
//! issue: 10104
//! notes: Harvested from rev-m88 (#10104) (h14). 
module Conf;
// trace: int is a primitive conforming to IComparable<int> through its Int32 declaration (rule 5), so Box<int> satisfies T: IComparable<T>.

public class Box<T> where T: IComparable<T>
end Box;

public class Use
  private _a: Box<int>?;
end Use;
