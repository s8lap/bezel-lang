//! case: s28_3_6_0013
//! doc: spec
//! section: 28.3.6
//! title: a boxed value may be returned at an Object result that lends
//! rule: a runtime-managed value at an `Object` or interface return type, such as a box or a string, which has no owner
//! cites: 28.3.6, 28.3.5
//! expect: accept
//! issue: 3054
module Conf;

public class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method OrOne(o: Object?): Object
    if o <> null then return o; end if;
    return 1;
  end OrOne;
end Program;
